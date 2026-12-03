#include "modbus.h"
#include "delay.h"

/* ==========================================================================
 * 485 芯片：DE 高 = 驱动总线（发送），RE 低 = 接收使能。
 * 所以方向脚高 = 发送，低 = 接收。
 *
 * 发送前  -> rs485_tx_mode()：让总线先转向再发首字节
 * 发送完成（TC 中断）-> rs485_rx_mode()：立刻释放总线
 * TC 中断里不能带延时，所以 rx_mode 里不做 delay。
 * ========================================================================== */

void rs485_init(void)
{
    GPIO_InitTypeDef gpio_cfg;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE);

    gpio_cfg.GPIO_Pin   = GPIO_Pin_8;
    gpio_cfg.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio_cfg.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOC, &gpio_cfg);

    /* 上电即接收态：若为发送态会持续驱动总线，所有从机都无法应答 */
    RS485_PIN_TO_RX();
}

/* 发送态：置位后等 2us，等 485 芯片真正把总线驱动起来，避免丢首字节 */
void rs485_tx_mode(void)
{
    RS485_PIN_TO_TX();
    delay_us(2);
}

/* 接收态：立即释放总线，可在 TC 中断里调用 */
void rs485_rx_mode(void)
{
    RS485_PIN_TO_RX();
}

