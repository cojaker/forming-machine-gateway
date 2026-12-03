#ifndef __EXTI_H
#define __EXTI_H

#include "sys.h"

/* 四按键事件号
 *   PA0 -> 加    PC4 -> 减    PC1 -> 返回主界面    PC5 -> 确定 / 移动光标
 * 中断只登记事件号，消抖与业务响应全部在主循环完成
 */
#define KEY_EVT_NONE    0
#define KEY_EVT_ADD     1      /* PA0 加 */
#define KEY_EVT_SUB     2      /* PC4 减 */
#define KEY_EVT_BACK    3      /* PC1 返回主界面 */
#define KEY_EVT_OK      4      /* PC5 确定 / 移动光标 */

void key_init(void);            /* 四按键 GPIO + EXTI 线 + NVIC 配置 */
u8   key_get_event(void);       /* 主循环调用：取事件并做 10ms 消抖 + 电平复查 */

#endif
