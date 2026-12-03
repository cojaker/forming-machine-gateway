#ifndef __APP_CLOUD_CMD_H
#define __APP_CLOUD_CMD_H

#include "sys.h"

/* ==========================================================================
 * 云端下发指令处理（Day5）
 *
 * 数据流：
 *   模组吐出 +MSUB: <topic>,<len>,<payload>
 *     -> app_cmd_on_line()   三个特征门禁 -> cJSON 解析 -> 先回执
 *     -> 写队列              每项一条"从机 + 寄存器 + 值"
 *     -> app_cmd_poll()      主循环每轮执行一项，写失败立即打告警
 *
 * 顺序上"先回执、后写寄存器"是刻意的：平台等回执有超时，
 * 而写 5 个寄存器最坏要 5 x 200ms，先写再回执很容易让平台判超时。
 * ========================================================================== */

void app_cmd_init(void);                /* 挂 cJSON 的静态池分配器，上电调一次 */
void app_cmd_on_line(const char *line); /* 4G 层每读到一行 URC 就交给它 */
void app_cmd_poll(void);                /* 主循环：有积压就写一项 */
u8   app_cmd_pending(void);             /* 还有几项没写 */

#endif
