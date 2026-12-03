#include "app_com_tim.h"
#include "timer.h"

/* ==========================================================================
 * 调度层：只做「计数到点 -> 置标志」，不在这里执行业务
 * 主循环按固定顺序消费标志，消一个清一个，保证任务互不阻塞
 * ========================================================================== */

volatile u8  flag_modbus_poll  = 0;
volatile u8  flag_speed_sample = 0;
volatile u8  flag_cloud_report = 0;
volatile u8  flag_cloud_down   = 0;
volatile u8  flag_weather      = 0;
volatile u8  flag_alarm_led    = 0;
volatile u32 g_sys_tick_ms     = 0;

static u16 s_cnt_modbus = 0;       /* 500ms 轮询计数 */
static u16 s_cnt_speed  = 0;       /* 10ms  采样计数 */
static u16 s_cnt_cloud  = 0;       /* 10s   云端上报计数 */
static u16 s_cnt_alarm  = 0;       /* 300ms 告警灯翻转计数 */
static u32 s_cnt_weather = 0;      /* 5min  天气/校时计数，300000 超 u16 范围 */

/* 启动 1ms 时基：period = 1000-1，prescaler = 72-1 */
void app_com_tim_init(void)
{
    timer3_init(1000 - 1, 72 - 1);
}

/* 每 1ms 进入一次，必须保持极短 */
void app_com_tim_isr_1ms(void)
{
    g_sys_tick_ms++;

    /* 500ms：推进一步 Modbus 轮询 */
    if (++s_cnt_modbus >= PERIOD_MODBUS_POLL_MS)
    {
        s_cnt_modbus      = 0;
        flag_modbus_poll  = 1;
    }

    /* 10ms：采一次车速
     * 采样放 10ms 而不是 500ms：10 点均值窗口 = 100ms，既能压住噪声，
     * 又不会像 500ms 采样那样产生 5 秒滞后。 */
    if (++s_cnt_speed >= PERIOD_SPEED_SAMPLE_MS)
    {
        s_cnt_speed       = 0;
        flag_speed_sample = 1;
    }

    /* 10s：置一次云端上报标志。
     * 10000 用 u16 装得下（上限 65535），不必为了它上 u32。
     * 5min 的天气周期是 300000，超了 u16 范围，到时单独用 u32 计数。 */
    if (++s_cnt_cloud >= PERIOD_CLOUD_REPORT_MS)
    {
        s_cnt_cloud       = 0;
        flag_cloud_report = 1;
    }

    /* 5min：置一次天气与校时标志。
     * 300000 超过 u16 上限（65535），这个计数必须用 u32。 */
    if (++s_cnt_weather >= PERIOD_WEATHER_MS)
    {
        s_cnt_weather = 0;
        flag_weather  = 1;
    }

    /* 300ms：告警 LED 翻转节拍。
     * 只置标志，真正的翻转放在主循环做——中断里不碰 GPIO，
     * 免得和主循环的 1Hz 慢闪抢同一个引脚。
     * 有报警时用这个 300ms 节拍快闪，无报警时仍走 500ms 慢闪。 */
    if (++s_cnt_alarm >= PERIOD_ALARM_LED_MS)
    {
        s_cnt_alarm    = 0;
        flag_alarm_led = 1;
    }
}
