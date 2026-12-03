#include "port.h"
#include "mbport.h"
#include "mbconfig.h"

/* ==========================================================================
 * FreeModbus RTU 主机 —— 定时器移植层（裸机，TIM2）
 *   1) T3.5 断帧定时（9600 波特率下约 4ms）—— 发送完成后等 3.5 字符时间
 *      总线静默，才算这一帧结束
 *   2) 从机响应超时（方案要求 200ms）
 *   3) 广播帧转换延时（200ms）
 *
 * 时基：72MHz/72 = 1MHz，ARR = 50-1 -> 每 50us 中断一次，
 *       协议栈初始化时传进来的就是「多少个 50us」（usTimeOut50us）
 * 中断优先级：抢占 1（与 UART4 同级，低于 TIM3 时基）
 * ========================================================================== */

static USHORT         s_t35_ticks  = 0;    /* T3.5 对应的 50us 个数 */
static volatile USHORT s_ticks_left = 0;   /* 剩余计数 */
static volatile UCHAR  s_running    = 0;   /* 1 = 定时器正在跑 */

static void vMBMasterPortTimerStart(USHORT usTicks)
{
    s_ticks_left = usTicks;
    TIM_SetCounter(TIM2, 0);
    TIM_ClearFlag(TIM2, TIM_FLAG_Update);
    TIM_ITConfig(TIM2, TIM_IT_Update, ENABLE);
    s_running = 1;
}

BOOL xMBMasterPortTimersInit(USHORT usTimeOut50us)
{
    TIM_TimeBaseInitTypeDef tim_cfg;
    NVIC_InitTypeDef        nvic_cfg;

    s_t35_ticks = usTimeOut50us;

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);

    tim_cfg.TIM_Period        = 50 - 1;      /* 50us */
    tim_cfg.TIM_Prescaler     = 72 - 1;      /* 1MHz */
    tim_cfg.TIM_ClockDivision = TIM_CKD_DIV1;
    tim_cfg.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM2, &tim_cfg);

    TIM_ClearFlag(TIM2, TIM_FLAG_Update);
    TIM_ITConfig(TIM2, TIM_IT_Update, DISABLE);  

    nvic_cfg.NVIC_IRQChannel                   = TIM2_IRQn;
    nvic_cfg.NVIC_IRQChannelPreemptionPriority = 1;
    nvic_cfg.NVIC_IRQChannelSubPriority        = 0;
    nvic_cfg.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic_cfg);

    TIM_Cmd(TIM2, ENABLE);

    return TRUE;
}

void xMBMasterPortTimersClose(void)
{
    TIM_ITConfig(TIM2, TIM_IT_Update, DISABLE);
    TIM_Cmd(TIM2, DISABLE);
}

/* T3.5 断帧定时：每收到一个字节重新装载一次，超时即认为一帧结束 */
void vMBMasterPortTimersT35Enable(void)
{
    vMBMasterPortTimerStart(s_t35_ticks);
}

/* 广播帧后的转换延时 */
void vMBMasterPortTimersConvertDelayEnable(void)
{
    vMBMasterPortTimerStart((USHORT)(MB_MASTER_DELAY_MS_CONVERT * 20));    /* ms -> 50us */
}

/* 从机响应超时，单步 200ms */
void vMBMasterPortTimersRespondTimeoutEnable(void)
{
    vMBMasterPortTimerStart((USHORT)(MB_MASTER_TIMEOUT_MS_RESPOND * 20));
}

void vMBMasterPortTimersDisable(void)
{
    s_running = 0;
    TIM_ITConfig(TIM2, TIM_IT_Update, DISABLE);
    TIM_ClearFlag(TIM2, TIM_FLAG_Update);
}

void TIM2_IRQHandler(void)
{
    if (TIM_GetITStatus(TIM2, TIM_IT_Update) != RESET)
    {
        TIM_ClearITPendingBit(TIM2, TIM_IT_Update);

        if (s_running != 0)
        {
            if (s_ticks_left > 0)
            {
                s_ticks_left--;
            }

            if (s_ticks_left == 0)
            {
                s_running = 0;
                TIM_ITConfig(TIM2, TIM_IT_Update, DISABLE);

                if (pxMBMasterPortCBTimerExpired != NULL)
                {
                    (void)pxMBMasterPortCBTimerExpired();
                }
            }
        }
    }
}
