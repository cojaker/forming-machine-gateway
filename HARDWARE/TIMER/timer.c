#include "timer.h"
#include "app_com_tim.h"

/* ==========================================================================
 * TIM3：全系统唯一 1ms 时基
 *   72MHz / 72 分频 = 1MHz 计数，ARR = 1000-1 -> 每 1000 计数溢出一次 = 1ms
 * ========================================================================== */

void timer3_init(u16 period, u16 prescaler)
{
    TIM_TimeBaseInitTypeDef tim_cfg;
    NVIC_InitTypeDef        nvic_cfg;

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);

    tim_cfg.TIM_Period        = period;
    tim_cfg.TIM_Prescaler     = prescaler;
    tim_cfg.TIM_ClockDivision = TIM_CKD_DIV1;
    tim_cfg.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM3, &tim_cfg);

    /* 先清标志再开中断：否则开中断瞬间就会误进一次 */
    TIM_ClearFlag(TIM3, TIM_FLAG_Update);
    TIM_ITConfig(TIM3, TIM_IT_Update, ENABLE);

    nvic_cfg.NVIC_IRQChannel                   = TIM3_IRQn;
    nvic_cfg.NVIC_IRQChannelPreemptionPriority = 0;
    nvic_cfg.NVIC_IRQChannelSubPriority        = 0;
    nvic_cfg.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic_cfg);

    TIM_Cmd(TIM3, ENABLE);
}

void TIM3_IRQHandler(void)
{
    if (TIM_GetITStatus(TIM3, TIM_IT_Update) != RESET)
    {
        TIM_ClearITPendingBit(TIM3, TIM_IT_Update);
        app_com_tim_isr_1ms();
    }
}

