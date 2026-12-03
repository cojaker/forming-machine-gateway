#include "app_speed.h"
#include "adc.h"
#include <stdio.h>

/* 滑动窗口：环形缓冲 + 累加和。
 * 每来一个新值，先减掉最老的那个再加新值，避免每次求和都要循环 10 次。 */

static u16 s_window[SPEED_WINDOW_LEN];
static u8  s_write_idx = 0;        /* 写入位置，同时也是最老值的位置 */
static u8  s_count     = 0;        /* 已填入的有效点数，上电后逐步涨到 10 */
static u32 s_sum       = 0;        /* 累加和 */
static u16 s_avg       = 0;        /* 当前均值 */

void app_speed_init(void)
{
    u8 i;

    for (i = 0; i < SPEED_WINDOW_LEN; i++)
    {
        s_window[i] = 0;
    }

    s_write_idx = 0;
    s_count     = 0;
    s_sum       = 0;
    s_avg       = 0;
}

void app_speed_sample(void)
{
    u16 raw = adc_read_raw();

    /* 顺序不能反：先减最老值，再覆盖，再加新值 */
    s_sum -= s_window[s_write_idx];
    s_window[s_write_idx] = raw;
    s_sum += raw;

    s_write_idx = (u8)((s_write_idx + 1) % SPEED_WINDOW_LEN);

    if (s_count < SPEED_WINDOW_LEN)
    {
        s_count++;
    }

    /* 未填满时按实际点数取平均：上电头 100ms 内也能给出合理值，
     * 而不是被 10 个初始 0 拉低成 1/10 */
    s_avg = (u16)(s_sum / (u32)s_count);
}

u16 app_speed_get_raw_avg(void)
{
    return s_avg;
}

u16 app_speed_get_x10(void)
{
    u32 value;

    /* 0~4095 -> 0~2000，先乘后除（u32 中间结果最大 4095*2000=8190000） */
    value = ((u32)s_avg * SPEED_MAX_X10) / SPEED_RAW_MAX;

    if (value > SPEED_MAX_X10)
    {
        value = SPEED_MAX_X10;
    }

    return (u16)value;
}

void app_speed_print(void)
{
    u16 value = app_speed_get_x10();

    printf("%u.%u", (unsigned int)(value / 10), (unsigned int)(value % 10));
}
