#include "usart.h"

/* ==========================================================================
 * printf 重定向
 *   1) __use_no_semihosting  不链接半主机，遗漏会变成链接错误而不是运行卡死
 *   2) FILE __stdout         库需要的 stdout 对象
 *   3) _sys_exit             库退出路径引用
 *   4) fputc                 真正的输出出口，写 USART1
 * ========================================================================== */

#pragma import(__use_no_semihosting)

struct __FILE
{
    int handle;
};

FILE __stdout;

void _sys_exit(int x)
{
    x = x;
}

/* 库内部的调试字符输出通道。__use_no_semihosting 生效时，只要链接了 scanf
 * 家族的某个函数，它就会引用 _ttywrch，链接器随即报 L6915E。
 * 这里给个空实现把字符丢掉——本工程所有日志都走 fputc -> USART1，
 * 不依赖这个通道，丢掉不影响任何功能。 */
void _ttywrch(int ch)
{
    (void)ch;
}


int fputc(int ch, FILE *f)
{
    while ((USART1->SR & 0x40) == 0)
    {
    }

    USART1->DR = (u8)ch;
    return ch;
}


void usart_init(u32 baudrate)
{
    GPIO_InitTypeDef  gpio_cfg;
    USART_InitTypeDef uart_cfg;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_USART1, ENABLE);

    /* PA9 -> TX，复用推挽：由 USART 外设驱动 */
    gpio_cfg.GPIO_Pin   = GPIO_Pin_9;
    gpio_cfg.GPIO_Mode  = GPIO_Mode_AF_PP;
    gpio_cfg.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio_cfg);

    /* PA10 -> RX，上拉输入：空闲保持高电平，防悬空误触发 */
    gpio_cfg.GPIO_Pin  = GPIO_Pin_10;
    gpio_cfg.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOA, &gpio_cfg);

    uart_cfg.USART_BaudRate            = baudrate;
    uart_cfg.USART_WordLength          = USART_WordLength_8b;
    uart_cfg.USART_StopBits            = USART_StopBits_1;
    uart_cfg.USART_Parity              = USART_Parity_No;
    uart_cfg.USART_Mode                = USART_Mode_Tx | USART_Mode_Rx;
    uart_cfg.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_Init(USART1, &uart_cfg);

    USART_Cmd(USART1, ENABLE);   
}

void uart_send_string(USART_TypeDef *uart, const char *str)
{
    while (*str != '\0')
    {
        while ((uart->SR & 0x40) == 0)
        {
        }

        uart->DR = (u8)(*str);
        str++;
    }
}

