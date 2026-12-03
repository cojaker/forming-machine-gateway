#ifndef __APP_SPEED_H
#define __APP_SPEED_H

#include "sys.h"

/* ==========================================================================
 * 车速：PC3 ADC 原始码 0~4095  ->  0~200.0 m/min
 *
 *   一、10 点滑动均值（SPEED_WINDOW_LEN = 10）
 *       累加和用 u32：10 点最大 40950 尚在 u16 范围内，但一旦把窗口改到
 *       17 点以上（17 * 4095 = 69615）就会溢出，选型时直接按 u32 留余量。
 *
 *   二、0~4095 线性映射到 0~2000（放大 10 倍存整数，即 0.0~200.0 m/min）
 *       全程不引浮点库，48KB RAM 的片子不为显示 1 位小数付 2KB 代价。
 * ========================================================================== */

#define SPEED_WINDOW_LEN    10         /* 滑动均值点数 */
#define SPEED_RAW_MAX       4095       /* 12 位 ADC 满量程 */
#define SPEED_MAX_X10       2000       /* 200.0 m/min，放大 10 倍 */

void app_speed_init(void);

/* 10ms 调一次：采一次 ADC，压入滑动窗口 */
void app_speed_sample(void);

/* 当前窗口均值（0~4095） */
u16  app_speed_get_raw_avg(void);

/* 车速 x10（0~2000，即 0.0~200.0 m/min） */
u16  app_speed_get_x10(void);

/* 打印 1 位小数，形如 123.4（不引浮点） */
void app_speed_print(void);

#endif
