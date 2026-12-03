#include "delay.h"

/* ==========================================================================
 * 延时驱动（SysTick 轮询版，不依赖 OS，不使能中断）
 *
 *   时钟源 HCLK/8 = 9MHz，1us 需要 9 个计数
 *   24 位计数器，单次上限约 1.86s，更长请用 delay_ms
 *   只能在主循环调用，禁止在中断里使用
 * ========================================================================== */

static u8 s_ticks_per_us = 0;       /* 每微秒的计数个数，72MHz 下为 9 */

void delay_init(void)
{
	SysTick_CLKSourceConfig(SysTick_CLKSource_HCLK_Div8);
	s_ticks_per_us = (u8)(SystemCoreClock / 8 / 1000000);
}
void delay_us(u32 us)
{
	u32 load;
	u32 ctrl;
	
	if(us==0)
	{
		return;
	}
	 load = us * s_ticks_per_us;
	if(load > 0xFFFFFF)
	{
			load = 0xFFFFFF;
	}
	SysTick->LOAD = load - 1;
	SysTick->VAL  = 0U;
  SysTick->CTRL |= SysTick_CTRL_ENABLE_Msk;
	do
	{
		 ctrl = SysTick->CTRL;
	}
	while ((ctrl & SysTick_CTRL_ENABLE_Msk) && !(ctrl & SysTick_CTRL_COUNTFLAG_Msk));//同时判 ENABLE 与 COUNTFLAG，防死循环
    SysTick->CTRL &= ~SysTick_CTRL_ENABLE_Msk;
    SysTick->VAL   = 0;
}
void delay_ms(u32 ms)
{
    while (ms >= 1000)
    {
        delay_us(1000000);
        ms -= 1000;
    }

    if (ms > 0)
    {
        delay_us(ms * 1000);
    }
}
void delay_xms(u32 ms)
{
    u32 i;

    for (i = 0; i < ms; i++)
    {
        delay_us(1000);
    }
}
