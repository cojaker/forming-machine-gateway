#include "4g.h"
#include "delay.h"
#include <string.h>

/* ==========================================================================
 * 4G 模组串口驱动：USART2 (PA2/PA3) 115200-8-N-1
 *
 * 数据流：硬件 -> 接收中断 -> 环形缓冲 -> mod_4g_read_line -> 主循环/状态机
 * ========================================================================== */

static u8  s_rx_buf[MOD_4G_RX_BUF_SIZE];    /* 环形缓冲，中断写、主循环读 */
static u16 s_rx_head = 0;               /* 写入位置，只在中断里改 */
static u16 s_rx_tail = 0;               /* 读出位置，只在主循环里改 */

static char s_line[MOD_4G_LINE_MAX];        /* 拼行暂存：一行可能被中断切成几段 */
static u16  s_line_len = 0;
static u8   s_line_overflow = 0;        /* 超长行标记，等 '\n' 时整行丢弃 */


void mod_4g_init(u32 baudrate)
{
    GPIO_InitTypeDef  gpio_cfg;
    USART_InitTypeDef uart_cfg;
    NVIC_InitTypeDef  nvic_cfg;

    /* USART2 挂 APB1，GPIOA 挂 APB2，两个时钟都要开 */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2, ENABLE);

    /* PA2 -> TX：复用推挽，由 USART 外设驱动引脚 */
    gpio_cfg.GPIO_Pin   = GPIO_Pin_2;
    gpio_cfg.GPIO_Mode  = GPIO_Mode_AF_PP;
    gpio_cfg.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio_cfg);

    /* PA3 -> RX：上拉输入，空闲保持高电平，避免悬空误判起止位 */
    gpio_cfg.GPIO_Pin  = GPIO_Pin_3;
    gpio_cfg.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOA, &gpio_cfg);

    uart_cfg.USART_BaudRate            = baudrate;
    uart_cfg.USART_WordLength          = USART_WordLength_8b;   /* 无校验，8 位数据 */
    uart_cfg.USART_StopBits            = USART_StopBits_1;
    uart_cfg.USART_Parity              = USART_Parity_No;
    uart_cfg.USART_Mode                = USART_Mode_Tx | USART_Mode_Rx;
    uart_cfg.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_Init(USART2, &uart_cfg);

    USART_ITConfig(USART2, USART_IT_RXNE, ENABLE);

    /* 抢占 2：低于 TIM3(0)、TIM2/UART4(1)，高于 USART1 与按键(3)
     * 模组应答不能丢，但也不该打断 50us 的 Modbus 时基 */
    nvic_cfg.NVIC_IRQChannel                   = USART2_IRQn;
    nvic_cfg.NVIC_IRQChannelPreemptionPriority = 2;
    nvic_cfg.NVIC_IRQChannelSubPriority        = 0;
    nvic_cfg.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic_cfg);

    USART_Cmd(USART2, ENABLE);

    s_rx_head       = 0;
    s_rx_tail       = 0;
    s_line_len      = 0;
    s_line_overflow = 0;
}

/* 发送部分 */


/* SR 寄存器两个标志位：
 *   bit7 TXE：发送数据寄存器空，可以写下一个字节
 *   bit6 TC ：最后一个字节已真正从移位寄存器发出去
 * 写 DR 前等 TXE；全部写完后再等 ，TC保证数据真的上了线（不是还在寄存器里） */
void mod_4g_send_bytes(const u8 *buf, u16 len)
{
    u16 i;

    for (i = 0; i < len; i++)
    {
        while ((USART2->SR & 0x80) == 0)
        {
        }
        USART2->DR = buf[i];
    }

    while ((USART2->SR & 0x40) == 0)
    {
    }
}

void mod_4g_send_string(const char *str)
{
    while (*str != '\0')
    {
        while ((USART2->SR & 0x80) == 0)
        {
        }
        USART2->DR = (u8)(*str);
        str++;
    }
}

void mod_4g_send_cmd(const char *cmd)
{
    mod_4g_send_string(cmd);
    mod_4g_send_string("\r\n");
}

/* 接收部分 */

void mod_4g_clear_rx(void)
{
    s_rx_tail       = s_rx_head;    /* 直接丢弃未读数据，不做逐字节清 */
    s_line_len      = 0;
    s_line_overflow = 0;
}

/* 从环形缓冲取字符拼成一行。
 * 返回 1：取到完整一行（已去掉 \r\n，空行不返回）
 * 返回 0：还没有完整的行 */
u8 mod_4g_read_line(char *buf, u16 size)//buf为输出缓冲区
{
    u8 ch;

    while (s_rx_tail != s_rx_head)
    {
        ch = s_rx_buf[s_rx_tail];
        s_rx_tail = (u16)((s_rx_tail + 1) % MOD_4G_RX_BUF_SIZE);

        if (ch == '\n')
        {
            if (s_line_overflow != 0)
            {
                /* 这一行太长，整行丢弃，避免半截数据被当成有效应答 */
                s_line_overflow = 0;
                s_line_len      = 0;
                continue;
            }

            s_line[s_line_len] = '\0';
            s_line_len = 0;

            if (s_line[0] == '\0')
            {
                continue;               /* 空行（连续 \r\n）直接跳过 */
            }

            if ((buf != 0) && (size > 0))
            {
                strncpy(buf, s_line, (size_t)(size - 1));
                buf[size - 1] = '\0';
            }

            return 1;
        }

        if (ch == '\r')
        {
            continue;                   /* 回车丢弃，只认 '\n' 作为行结束 */
        }

        /* 数据模式提示符 '>': 模组回这个符号时不带回车换行，
         * 如果只按 '\n' 分行，会永远等不到这一行。
         * 只有在行首遇到 '>' 才当作独立一行返回，
         * 出现在行中间的 '>' 仍按普通字符处理，避免误截断正常应答。 */
        if ((ch == '>') && (s_line_len == 0))
        {
            if ((buf != 0) && (size > 1))
            {
                buf[0] = '>';
                buf[1] = '\0';
            }
            return 1;
        }

        if (s_line_len < (MOD_4G_LINE_MAX - 1))
        {
            s_line[s_line_len] = (char)ch;
            s_line_len++;
        }
        else
        {
            s_line_overflow = 1;        /* 标记超长，等 '\n' 时整行丢掉 */
        }
    }

    return 0;
}
/* 直接从环形缓冲取原始字节，不做分行。
 * 专供天气使用：响应体最后一截没有 '\r\n'，按行取会卡死在"等一行"上。
 * 与 read_line 的区别：不等 '\n'，有多少给多少，由调用者自己扫关键字。 */
u16 mod_4g_read_raw(u8 *buf, u16 size)
{
    u16 n = 0;

    if ((buf == 0) || (size == 0))
    {
        return 0;
    }

    while ((s_rx_tail != s_rx_head) && (n < size))
    {
        buf[n] = s_rx_buf[s_rx_tail];
        s_rx_tail = (u16)((s_rx_tail + 1) % MOD_4G_RX_BUF_SIZE);
        n++;
    }

    return n;
}

/* 等待类接口  */

u8 mod_4g_wait_line(const char *keyword, u32 timeout_ms)
{
    char line[MOD_4G_LINE_MAX];
    u32  waited = 0;

    while (waited < timeout_ms)
    {
        if (mod_4g_read_line(line, (u16)sizeof(line)) == 0)
        {
            delay_ms(1);                /* 没数据才等多 1ms */
        }
        else if (strstr(line, keyword) != 0)
        {
            return 1;
        }

        waited++;                       /* 每轮都推进时间，防止持续有数据时死等 */
    }

    return 0;
}

u8 mod_4g_wait_ok(u32 timeout_ms)
{
    char line[MOD_4G_LINE_MAX];
    u32  waited = 0;

    while (waited < timeout_ms)
    {
        if (mod_4g_read_line(line, (u16)sizeof(line)) == 0)
        {
            delay_ms(1);
        }
        else if (strcmp(line, "OK") == 0)
        {
            return 1;
        }
        else if (strstr(line, "ERROR") != 0)
        {
            /* 包含 "+CME ERROR: xxx" 的情况，一律算失败 */
            return 0;
        }

        waited++;
    }

    return 0;
}


/* 接收中断 */


/* 中断里只做一件事：把字节搬进环形缓冲，不解析、不打印、不阻塞。
 * 缓冲满时丢弃新字节而不是覆盖旧数据：已收到的一半指令比新来的 URC 更值钱。 */
void USART2_IRQHandler(void)
{
    u8  ch;
    u16 next;

    if (USART_GetITStatus(USART2, USART_IT_RXNE) != RESET)
    {
        ch = (u8)USART_ReceiveData(USART2);     /* 读 DR 同时清 RXNE */

        next = (u16)((s_rx_head + 1) % MOD_4G_RX_BUF_SIZE);
        if (next != s_rx_tail)
        {
            s_rx_buf[s_rx_head] = ch;
            s_rx_head = next;
        }
    }

    /* 溢出错误：不读 DR 的话 ORE 一直挂着，接收会彻底停掉 */
    if (USART_GetFlagStatus(USART2, USART_FLAG_ORE) != RESET)
    {
        (void)USART_ReceiveData(USART2);
    }
}
