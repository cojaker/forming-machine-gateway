#include "port.h"
#include "mbport.h"
#include "modbus.h"

/* ==========================================================================
 * 硬件：UART4  PC10(TX) / PC11(RX)，方向脚 PC8（高电平 = 发送）
 * 参数：9600-8-E-1（8 数据位 + 偶校验 => 寄存器字长要写 9 位）
 *   1) 发送首字节前必须先拉高 PC8 并等 2us，让 485 芯片把总线驱动起来，
 *      否则从机地址字节会被吃掉，从机不应答
 *   2) 发送完不能立刻切回接收：最后一字节还在移位寄存器里，
 *      必须等 TC（发送完成）中断里再切，否则尾字节被截断
 *   3) 切回接收后要清一次 RX 残留：若 485 的 RE 常使能，
 *      发送期间自己发出的字节会被收进 RDR，不清掉则从机应答首字节错位
 * ========================================================================== */


static void vMBMasterPortSerialConfigure(ULONG ulBaudRate, UCHAR ucDataBits, eMBParity eParity)
{
    GPIO_InitTypeDef  gpio_cfg;
    USART_InitTypeDef uart_cfg;
    NVIC_InitTypeDef  nvic_cfg;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_UART4, ENABLE);

    /* PC10 -> UART4_TX，复用推挽 */
    gpio_cfg.GPIO_Pin   = GPIO_Pin_10;
    gpio_cfg.GPIO_Mode  = GPIO_Mode_AF_PP;
    gpio_cfg.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOC, &gpio_cfg);

    /* PC11 -> UART4_RX，上拉输入 */
    gpio_cfg.GPIO_Pin  = GPIO_Pin_11;
    gpio_cfg.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOC, &gpio_cfg);

    uart_cfg.USART_BaudRate = ulBaudRate;

    /* 带校验时校验位占掉帧格式里一位，所以 8 数据位要写成 9 位字长 */
    uart_cfg.USART_WordLength =
        ((ucDataBits == 8) && (eParity != MB_PAR_NONE)) ? USART_WordLength_9b
                                                        : USART_WordLength_8b;

    switch (eParity)
    {
        case MB_PAR_EVEN: uart_cfg.USART_Parity = USART_Parity_Even; break;
        case MB_PAR_ODD:  uart_cfg.USART_Parity = USART_Parity_Odd;  break;
        default:          uart_cfg.USART_Parity = USART_Parity_No;   break;
    }

    uart_cfg.USART_StopBits            = USART_StopBits_1;
    uart_cfg.USART_Mode                = USART_Mode_Tx | USART_Mode_Rx;
    uart_cfg.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_Init(UART4, &uart_cfg);

    /* 抢占 1，与 TIM2 同级（低于 TIM3 时基） */
    nvic_cfg.NVIC_IRQChannel                   = UART4_IRQn;
    nvic_cfg.NVIC_IRQChannelPreemptionPriority = 1;
    nvic_cfg.NVIC_IRQChannelSubPriority        = 1;
    nvic_cfg.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic_cfg);

    USART_Cmd(UART4, ENABLE);

    rs485_rx_mode();        /* 上电默认接收态 */
}


BOOL xMBMasterPortSerialInit(UCHAR ucPort, ULONG ulBaudRate, UCHAR ucDataBits, eMBParity eParity)
{
    (void)ucPort;           /* 本工程只有一路 485，忽略端口号 */
    vMBMasterPortSerialConfigure(ulBaudRate, ucDataBits, eParity);
    return TRUE;
}


void xMBMasterPortSerialClose(void)
{
    USART_ITConfig(UART4, USART_IT_RXNE, DISABLE);
    USART_ITConfig(UART4, USART_IT_TXE, DISABLE);
    USART_ITConfig(UART4, USART_IT_TC, DISABLE);
    USART_Cmd(UART4, DISABLE);
    rs485_rx_mode();
}


void vMBMasterPortClose(void)
{
    xMBMasterPortSerialClose();
}

void vMBMasterPortSerialEnable(BOOL xRxEnable, BOOL xTxEnable)
{
    if (xRxEnable)
    {
        if (USART_GetFlagStatus(UART4, USART_FLAG_TC) != RESET)
        {
            USART_ITConfig(UART4, USART_IT_RXNE, ENABLE);
        }
    }
    else
    {
        USART_ITConfig(UART4, USART_IT_RXNE, DISABLE);
    }

    if (xTxEnable)
    {
        rs485_tx_mode();
        USART_ITConfig(UART4, USART_IT_TXE, ENABLE);
    }
    else
    {
        USART_ITConfig(UART4, USART_IT_TXE, DISABLE);
        USART_ITConfig(UART4, USART_IT_TC, ENABLE);
    }
}

INLINE BOOL xMBMasterPortSerialGetByte(CHAR *pucByte)
{
    *pucByte = (CHAR)(UART4->DR & 0xFF);       /* 读 DR 同时清 RXNE */
    return TRUE;
}

INLINE BOOL xMBMasterPortSerialPutByte(CHAR ucByte)
{
    UART4->DR = (UCHAR)ucByte;
    return TRUE;
}

void UART4_IRQHandler(void)
{
    if (USART_GetITStatus(UART4, USART_IT_RXNE) != RESET)
    {
        if (pxMBMasterFrameCBByteReceived != NULL)
        {
            (void)pxMBMasterFrameCBByteReceived();
        }
    }

    if (USART_GetITStatus(UART4, USART_IT_TXE) != RESET)
    {
        if (pxMBMasterFrameCBTransmitterEmpty != NULL)
        {
            (void)pxMBMasterFrameCBTransmitterEmpty();
        }
    }

    if (USART_GetITStatus(UART4, USART_IT_TC) != RESET)
    {
        USART_ITConfig(UART4, USART_IT_TC, DISABLE);

        rs485_rx_mode();        /* 先释放总线，再清标志 */

        /* 清 TC：ST 库的软件序列是「读 SR + 写 DR」，写 DR 会塞一个哑字节。
         * 因为上一行已把方向切回接收，这个哑字节上不了总线，不会污染帧。 */
        USART_ClearITPendingBit(UART4, USART_IT_TC);

        /* 清回显残留：读 SR 再读 DR，同时清 RXNE 与 ORE */
        (void)UART4->SR;
        (void)UART4->DR;

        USART_ITConfig(UART4, USART_IT_RXNE, ENABLE);   /* 可以收应答了 */
    }
}
