#ifndef __APP_MODBUS_H
#define __APP_MODBUS_H

#include "sys.h"

/* ==========================================================================
 * FreeModbus 主机 —— 应用层
 *
 *   app_modbus_init()          初始化协议栈（RTU / 9600 / 偶校验）并使能
 *   app_modbus_poll()          主循环每轮调用，驱动协议栈状态机
 *   app_modbus_poll_slaves()   三从机分时轮询（每 500ms 读一台）
 *   app_modbus_read_e5cc()     单读从站 1，用于单机联调
 *
 * 数据链：从机应答 -> eMBMasterRegHoldingCB -> g_slave_regs[3][4] -> 应用取值
 * ========================================================================== */

/* 从机地址（Modbus 从站号） */
#define SLAVE_ADDR_E5CC     1      /* E5CC 温控表 */
#define SLAVE_ADDR_PRESS    2      /* 压力变送器  */
#define SLAVE_ADDR_ENERGY   3      /* 能耗仪表    */

/* 从机数量：轮询状态机按这个数取模 */
#define SLAVE_NUM           3

/* ---- 从站1 E5CC：寄存器偏移（0 基，对应 40001 起） ---- */
#define E5CC_REG_PV         0      /* 40001 当前温度 PV，单位 0.1℃ */
#define E5CC_REG_SV         1      /* 40002 设定温度 SV，单位 0.1℃ */
#define E5CC_REG_RSV        2      /* 40003 保留 */
#define E5CC_REG_ALM        3      /* 40004 报警状态 */
#define E5CC_REG_NUM        4      /* 一次连读 4 个寄存器 */

/* ---- 从站2 压力变送器：1 个寄存器，单位 0.01MPa ---- */
#define PRESS_REG_P         0      /* 40001 压力值 */
#define PRESS_REG_NUM       1

/* ---- 从站3 能耗仪表：3 个寄存器 ---- */
#define ENERGY_REG_POWER    0      /* 40001 功率 */
#define ENERGY_REG_STEAM    1      /* 40002 蒸汽流量 */
#define ENERGY_REG_TOTAL    2      /* 40003 累计能耗 */
#define ENERGY_REG_NUM      3

/* 掉线判定：同一从机连续失败这么多次，判为掉线 */
#define SLAVE_OFFLINE_TH    2

/* 协议栈通信统计（回调里只累加，打印统一放主循环） */
extern volatile u16 g_mb_ok_cnt;          /* 成功应答次数 */
extern volatile u16 g_mb_timeout_cnt;     /* 响应超时次数 */
extern volatile u16 g_mb_recv_err_cnt;    /* 收到非法数据次数 */
extern volatile u16 g_mb_exec_err_cnt;    /* 从机异常应答次数 */

/* 各从机寄存器原始缓存：[从机序号 - 1][寄存器偏移] */
extern u16 g_slave_regs[SLAVE_NUM][4];

/* 从机在线状态：1 = 在线，0 = 掉线（连续失败达阈值） */
extern u8 g_slave_online[SLAVE_NUM];

/* 从机连续失败计数（成功一次清零） */
extern u8 g_slave_fail_cnt[SLAVE_NUM];

/* 上一轮实际轮询的从机下标：0/1/2，主循环打印用 */
extern u8 g_last_polled_idx;

void app_modbus_init(void);
void app_modbus_poll(void);

/* 三从机分时轮询：内部 0 -> 1 -> 2 -> 0 循环，每次只读一台
 * 返回 0 表示本轮成功，非 0 为 FreeModbus 错误码：
 *   1=非法寄存器  2=非法参数  3=接收数据错
 *   4=响应超时    5=主机忙    6=执行功能错 */
u8   app_modbus_poll_slaves(void);

/* 单读从站1（E5CC）40001~40004，用于单机联调，返回同上 */
u8   app_modbus_read_e5cc(void);

/* ---- 取值：寄存器原始值 ---- */

/* 写一个保持寄存器：slave_idx 0~2, reg_idx 0~3, 返回 0 = 成功 */
u8  app_modbus_write_reg(u8 slave_idx, u8 reg_idx, u16 value);

s16 app_modbus_get_pv(void);        /* 0.1℃    */
s16 app_modbus_get_sv(void);        /* 0.1℃    */
u16 app_modbus_get_alm(void);       /* 报警状态字 */
s16 app_modbus_get_press(void);     /* 0.01MPa */
u16 app_modbus_get_power(void);     /* 功率     */
u16 app_modbus_get_steam(void);     /* 蒸汽流量 */
u16 app_modbus_get_energy(void);    /* 累计能耗 */

/* 打印 0.1 单位的值：235 -> "23.5"，-15 -> "-1.5" */
void app_modbus_print_x10(s16 value);

/* 打印 0.01 单位的值：85 -> "0.85"，1234 -> "12.34" */
void app_modbus_print_x100(s16 value);

#endif
