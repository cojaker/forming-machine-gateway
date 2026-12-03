#ifndef __APP_THRESHOLD_H
#define __APP_THRESHOLD_H

#include "sys.h"

/* ==========================================================================
 * 阈值上限表（Day5）
 *
 * 6 个参数的上限阈值集中在这里管理：设置页改的是这一份，报警判断读的也是
 * 这一份，避免"界面显示一个值、判断用另一个值"这种分叉。
 *
 * 定点约定（与采集侧一致，全程不引浮点）：
 *   TEMP / SPEED / POWER / STEAM / ENERGY   放大 10 倍   （80.0C 存 800）
 *   PRESS                                   放大 100 倍  （1.20MPa 存 120）
 *
 * 索引顺序必须与主界面 6 行完全一致，设置页按索引逐行往下排。
 * ========================================================================== */

#define THR_IDX_TEMP      0
#define THR_IDX_SPEED     1
#define THR_IDX_PRESS     2
#define THR_IDX_POWER     3
#define THR_IDX_STEAM     4
#define THR_IDX_ENERGY    5
#define THR_IDX_NUM       6

void        app_thr_init(void);             /* 恢复出厂默认值，上电调一次 */
s16         app_thr_get(u8 idx);            /* 取当前阈值，返回定点原值 */
void        app_thr_set(u8 idx, s16 value); /* 直接赋值，越界自动钳位 */
void        app_thr_step_up(u8 idx);        /* 加一个步进 */
void        app_thr_step_down(u8 idx);      /* 减一个步进 */
u8          app_thr_is_x100(u8 idx);        /* 1 = 该阈值按 0.01 精度存储 */
s16         app_thr_step(u8 idx);           /* 当前步进值，日志用 */
const char *app_thr_name(u8 idx);           /* "TEMP" 等，界面标签与日志共用 */
const char *app_thr_unit(u8 idx);           /* "C" / "m/min" / "MPa" ... */

#endif
