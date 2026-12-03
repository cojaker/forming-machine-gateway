#include "led.h"

void led_init(void)
{
    GPIO_InitTypeDef gpio_cfg;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);

    gpio_cfg.GPIO_Pin   = GPIO_Pin_6;
    gpio_cfg.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio_cfg.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio_cfg);

    LED_OFF();
}

