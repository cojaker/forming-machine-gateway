#ifndef __APP_COM_TIM_H
#define __APP_COM_TIM_H

#include "sys.h"

/* ==========================================================================
 * 全局任务周期定义（单位 ms）
 * ========================================================================== */
#define PERIOD_MODBUS_POLL_MS    500       /* RS485 分时轮询步进 */
#define PERIOD_SPEED_SAMPLE_MS   10        /* 车速 ADC 采样 */
#define PERIOD_CLOUD_REPORT_MS   10000     /* 云端 6 参数上报 */
#define PERIOD_CLOUD_DOWN_MS     10        /* 云端下发检测 */
#define PERIOD_WEATHER_MS        300000    /* 天气 / 基站时间刷新 5min */
#define PERIOD_ALARM_LED_MS      300       /* 告警 LED 翻转 */

/* ==========================================================================
 * 调度标志：1ms 中断里置 1，主循环顺序消费后清 0
 *   ——「中断置位，主循环消费」是本工程唯一的任务调度方式
 * ========================================================================== */
extern volatile u8  flag_modbus_poll;    /* 500ms ：推进一步 Modbus 轮询 */
extern volatile u8  flag_speed_sample;   /* 10ms  ：采一次车速 ADC */
extern volatile u8  flag_cloud_report;   /* 10s   ：上报物模型属性 */
extern volatile u8  flag_cloud_down;     /* 10ms  ：检查云端下发帧 */
extern volatile u8  flag_weather;        /* 5min  ：取天气与基站时间 */
extern volatile u8  flag_alarm_led;      /* 300ms ：告警 LED 电平翻转 */

/* 上电至今的毫秒数，由 1ms 中断累加（计时、超时比较、日志时间戳） */
extern volatile u32 g_sys_tick_ms;

void app_com_tim_init(void);        /* 启动 TIM3 1ms 时基 */
void app_com_tim_isr_1ms(void);     /* 1ms 节拍业务，仅允许 TIM3 中断调用 */

#endif
