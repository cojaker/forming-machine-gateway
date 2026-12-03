#ifndef __TIMER_H
#define __TIMER_H

#include "sys.h"

/* TIM3 全系统唯一 1ms 时基
 *   period    : 自动重装值（本工程传 999，即 1000 个计数）
 *   prescaler : 预分频（本工程传 71，即 72 分频）
 *   72MHz / 72 = 1MHz -> 每计数 1us -> 1000 计数 = 1ms
 */
void timer3_init(u16 period, u16 prescaler);

#endif
