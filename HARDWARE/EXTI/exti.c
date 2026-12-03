#include "exti.h"
#include "delay.h"
#include "app_com_tim.h"

/* ==========================================================================
 *   电平约定：PA0(WKUP) 按下为高 -> 下拉输入 + 上升沿触发
 *             PC1/PC4/PC5 按下为低 -> 上拉输入 + 下降沿触发
 *
 *   消抖分两级，都遵守"中断只登记、主循环消费"的框架：
 *     中断侧：事件没被取走前不覆盖，抖动期内的重复边沿不会把事件刷掉
 *     主循环侧：边沿时刻 + 10ms 二次电平确认 + 30ms 同键重复抑制
 *
 *   为什么主循环侧要用"边沿时刻"而不是只看当前电平：
 *     主循环会被 AT 命令阻塞 0.5~1 秒（等模组应答）。如果这段时间里按下又
 *     松开，主循环回来时引脚早已恢复，只读电平会把这真实的一次按键当成
 *     抖动丢掉。改成"记录按下发生在什么时候"，阻塞期间的按键也能补上。
 * ========================================================================== */

#define KEY_CONFIRM_MS      10     /* 二次电平确认窗口 */
#define KEY_REPEAT_MS       30     /* 同键重复边沿抑制窗口（机械抖动 5~20ms） */
#define KEY_VALID_MAX_MS    800    /* 边沿登记到被取走的最大延迟，超时视为过期 */

volatile u8  g_key_event = KEY_EVT_NONE;
volatile u32 g_key_tick  = 0;        /* 边沿发生的时刻，紧跟事件一起被消费 */

static u8 key_is_pressed(u8 event)
{
    switch (event)
    {
        case KEY_EVT_ADD:
            return (GPIO_ReadInputDataBit(GPIOA, GPIO_Pin_0) == 1) ? 1 : 0;

        case KEY_EVT_SUB:
            return (GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_4) == 0) ? 1 : 0;

        case KEY_EVT_BACK:
            return (GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_1) == 0) ? 1 : 0;

        case KEY_EVT_OK:
            return (GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_5) == 0) ? 1 : 0;

        default:
            return 0;
    }
}

void key_init(void)
{
    GPIO_InitTypeDef gpio_cfg;
    EXTI_InitTypeDef exti_cfg;
    NVIC_InitTypeDef nvic_cfg;

    /* AFIO 时钟必须开：EXTI 线到引脚的映射寄存器在 AFIO 里 */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOC |
                           RCC_APB2Periph_AFIO, ENABLE);

    /* PA0：WKUP 键，按下为高 -> 下拉输入 */
    gpio_cfg.GPIO_Pin   = GPIO_Pin_0;
    gpio_cfg.GPIO_Mode  = GPIO_Mode_IPD;
    gpio_cfg.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio_cfg);

    /* PC1 / PC4 / PC5：按下为低 -> 上拉输入 */
    gpio_cfg.GPIO_Pin  = GPIO_Pin_1 | GPIO_Pin_4 | GPIO_Pin_5;
    gpio_cfg.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOC, &gpio_cfg);

    /* 引脚 -> EXTI 线映射（线号等于引脚号） */
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOA, GPIO_PinSource0);
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOC, GPIO_PinSource1);
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOC, GPIO_PinSource4);
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOC, GPIO_PinSource5);

    exti_cfg.EXTI_Mode    = EXTI_Mode_Interrupt;
    exti_cfg.EXTI_LineCmd = ENABLE;

    /* PA0：上升沿 */
    exti_cfg.EXTI_Line    = EXTI_Line0;
    exti_cfg.EXTI_Trigger = EXTI_Trigger_Rising;
    EXTI_Init(&exti_cfg);

    /* PC1 / PC4 / PC5：下降沿 */
    exti_cfg.EXTI_Trigger = EXTI_Trigger_Falling;

    exti_cfg.EXTI_Line = EXTI_Line1;
    EXTI_Init(&exti_cfg);

    exti_cfg.EXTI_Line = EXTI_Line4;
    EXTI_Init(&exti_cfg);

    exti_cfg.EXTI_Line = EXTI_Line5;
    EXTI_Init(&exti_cfg);

    /* 抢占 3：按键优先级最低，人手动作不需要快速响应 */
    nvic_cfg.NVIC_IRQChannelPreemptionPriority = 3;
    nvic_cfg.NVIC_IRQChannelSubPriority        = 0;
    nvic_cfg.NVIC_IRQChannelCmd                = ENABLE;

    nvic_cfg.NVIC_IRQChannel = EXTI0_IRQn;
    NVIC_Init(&nvic_cfg);

    nvic_cfg.NVIC_IRQChannel = EXTI1_IRQn;
    NVIC_Init(&nvic_cfg);

    nvic_cfg.NVIC_IRQChannel = EXTI4_IRQn;
    NVIC_Init(&nvic_cfg);

    nvic_cfg.NVIC_IRQChannel = EXTI9_5_IRQn;    /* PC5 落在 EXTI5，与 6~9 共用向量 */
    NVIC_Init(&nvic_cfg);
}

u8 key_get_event(void)
{
    static u32 last_tick = 0;           /* 上一次有效按键的时刻 */
    static u8  last_evt  = KEY_EVT_NONE;/* 上一次有效按键的事件号 */

    u8  event;
    u32 edge_tick;
    u32 now;

    /* 临界区：取事件的同时取走它的边沿时刻，这两步不能被中断拆开，
     * 否则可能出现"读到旧事件 + 新时刻"的错配。 */
    __disable_irq();
    event       = g_key_event;
    edge_tick   = g_key_tick;
    g_key_event = KEY_EVT_NONE;
    g_key_tick  = 0;
    __enable_irq();

    if (event == KEY_EVT_NONE)
    {
        return KEY_EVT_NONE;
    }

    now = g_sys_tick_ms;

    /* 1) 过期边沿丢弃：主循环被 AT 命令阻塞太久，这次按下早已是老黄历 */
    if ((u32)(now - edge_tick) > KEY_VALID_MAX_MS)
    {
        return KEY_EVT_NONE;
    }

    /* 2) 同键 30ms 内重复边沿丢弃：这是触点抖动，不是第二次按键 */
    if ((last_evt == event) && ((u32)(now - last_tick) < KEY_REPEAT_MS))
    {
        return KEY_EVT_NONE;
    }

    /* 3) 10ms 二次电平确认：只对刚发生的边沿做。
     *    边沿已经过去 10ms 以上，说明主循环当时在忙、人早已松手，
     *    此刻读电平一定是松开状态，不能据此判成抖动。 */
    if ((u32)(now - edge_tick) < KEY_CONFIRM_MS)
    {
        delay_ms(KEY_CONFIRM_MS - (u32)(now - edge_tick));

        if (key_is_pressed(event) == 0)
        {
            return KEY_EVT_NONE;        /* 电平已回弹：干扰脉冲，丢弃 */
        }
    }

    last_evt  = event;
    last_tick = now;

    return event;
}

void EXTI0_IRQHandler(void)
{
    if (EXTI_GetITStatus(EXTI_Line0) != RESET)
    {
        /* 未被取走的事件不覆盖：抖动期内的重复边沿直接丢掉，
         * 保证一次按下只登记一次。 */
        if (g_key_event == KEY_EVT_NONE)
        {
            g_key_event = KEY_EVT_ADD;
            g_key_tick  = g_sys_tick_ms;
        }
        EXTI_ClearITPendingBit(EXTI_Line0);
    }
}

void EXTI1_IRQHandler(void)
{
    if (EXTI_GetITStatus(EXTI_Line1) != RESET)
    {
        if (g_key_event == KEY_EVT_NONE)
        {
            g_key_event = KEY_EVT_BACK;
            g_key_tick  = g_sys_tick_ms;
        }
        EXTI_ClearITPendingBit(EXTI_Line1);
    }
}

void EXTI4_IRQHandler(void)
{
    if (EXTI_GetITStatus(EXTI_Line4) != RESET)
    {
        if (g_key_event == KEY_EVT_NONE)
        {
            g_key_event = KEY_EVT_SUB;
            g_key_tick  = g_sys_tick_ms;
        }
        EXTI_ClearITPendingBit(EXTI_Line4);
    }
}

void EXTI9_5_IRQHandler(void)
{
    if (EXTI_GetITStatus(EXTI_Line5) != RESET)
    {
        if (g_key_event == KEY_EVT_NONE)
        {
            g_key_event = KEY_EVT_OK;
            g_key_tick  = g_sys_tick_ms;
        }
        EXTI_ClearITPendingBit(EXTI_Line5);
    }
}
