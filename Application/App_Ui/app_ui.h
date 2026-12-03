#ifndef __APP_UI_H
#define __APP_UI_H

#include "sys.h"

/* ==========================================================================
 * 主界面：160x128 横屏，6 参数分区显示，500ms 刷新
 *
 * 128 行按 16 像素一块，正好切 8 块：
 *   y 0   ~ 15   标题栏（深蓝底白字，中间天气 / 右侧时间）
 *   y 16  ~ 31   温度    TEMP    23.5 C
 *   y 32  ~ 47   车速    SPEED   60.6 m/min
 *   y 48  ~ 63   压力    PRESS   0.85 MPa
 *   y 64  ~ 79   功率    POWER   12.0 kW
 *   y 80  ~ 95   蒸汽    STEAM   3.5 t/h
 *   y 96  ~ 111  能耗    ENERGY  123.4 kWh
 *   y 112 ~ 127  状态条  [NORMAL] / [ALARM] / [ALARM] E5!
 *
 * 静态框架只画一次，数值区每 500ms 局部重绘，避免整屏闪烁。
 * Day5 新增：超限/掉线的行数值变红；第二页为阈值设置页，选中行整行反白。
 * ========================================================================== */

/* 页面号：主循环用它决定同一个按键在不同页面下的含义 */
#define APP_UI_PAGE_MAIN     0
#define APP_UI_PAGE_SETTING  1

void app_ui_init(void);                 /* 初始化 LCD 并画主界面，只在 main 里调一次 */
void app_ui_show_main(void);            /* 只重画主界面框架，不再重新初始化 LCD */
void app_ui_refresh(void);              /* 500ms 调一次，刷新 6 个数值与状态条 */
void app_ui_show_setting(u8 cursor);    /* 画阈值设置页，cursor 为高亮行 0~5 */

#endif
