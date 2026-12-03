#include "app_ui.h"
#include "lcd.h"
#include "app_speed.h"
#include "app_threshold.h"
#include "app_alarm.h"
#include "App_FreeModbus_DataProcess.h"
#include "App_4g_DataProcess.h"
#include <stdio.h>
#include <string.h>

/* 128 行正好切成 8 个 16 像素块：标题栏 0~15，6 行 16~111，状态条 112~127。
 * 行距从 Day3 的 17 压到 16（8x16 字模紧贴），腾出的 16 像素给底部状态条。
 * 注意 lcd_fill 的 y 区间是闭区间，所以每行只能占 y ~ y+15，不能多一格。 */
#define ROW_TEMP       16
#define ROW_SPEED      32
#define ROW_PRESS      48
#define ROW_POWER      64
#define ROW_STEAM      80
#define ROW_ENERGY     96

#define ROW_STEP       16        /* 行距，设置页按索引算 y 时也用这个 */
#define STATUS_Y       112       /* 底部状态条起始 y */

#define LABEL_X        2
#define VALUE_RIGHT    157       /* 数值右对齐到这里 */
#define VALUE_X_MIN    46        /* 数值区左边界，避免压到标签 */

/* 状态条当前画的是哪一态，避免每 500ms 无条件重画导致闪烁 */
#define STATUS_NORMAL  0
#define STATUS_ALARM   2
#define STATUS_E5      3
static u8 s_status_code = 0xFF;

/* ---------------- 数值格式化（不引浮点库） ---------------- */

static void ui_format_x10(char *buf, s16 value)
{
    if (value < 0) { sprintf(buf, "-%d.%d", (int)((-value) / 10), (int)((-value) % 10)); }
    else           { sprintf(buf, "%d.%d",  (int)(value / 10),      (int)(value % 10)); }
}

static void ui_format_x100(char *buf, s16 value)
{
    if (value < 0) { sprintf(buf, "-%d.%02d", (int)((-value) / 100), (int)((-value) % 100)); }
    else           { sprintf(buf, "%d.%02d",  (int)(value / 100),    (int)(value % 100)); }
}

static void ui_append(char *dst, const char *src)
{
    u8 len = (u8)strlen(dst);

    while (*src != '\0')
    {
        dst[len] = *src;
        len++;
        src++;
    }
    dst[len] = '\0';
}

/* 追加摄氏度自绘字模（0x01 是 LCD 驱动里的特殊字形索引） */
static void ui_append_deg_c(char *dst)
{
    u8 len = (u8)strlen(dst);

    dst[len]     = (char)LCD_CHAR_DEGC;
    dst[len + 1] = '\0';
}

/* 右对齐输出一个数值：先按宽度算起点，清背景后写字 */
static void ui_draw_value(u16 y, const char *text, u16 color)
{
    u16 width = lcd_str_width(text);
    u16 x     = (u16)(VALUE_RIGHT - width);

    if (x < VALUE_X_MIN) { x = VALUE_X_MIN; }
    if ((u16)(x + width) > LCD_WIDTH) { return; }

    /* 擦除区固定从 VALUE_X_MIN 到 VALUE_RIGHT，不能从新值起点 x 开始擦：
     * 新值比旧值短的时候（例如报警时是 "18.0"、恢复后是 "0.4"），
     * 从 x 起擦会留下旧值左侧那一截，屏幕上就会出现"红 18 + 白 0.42"这种残影。
     * 固定区每行 112x16 像素，6 行合计约 6ms，500ms 周期内占比 1%，可以忽略。 */
    lcd_fill(VALUE_X_MIN, y, VALUE_RIGHT, (u16)(y + 15U), LCD_BLACK);
    lcd_show_string(x, y, text, color, LCD_BLACK);
}

/* ---------------- 底部状态条 ---------------- */

/* 把三个触发源压成一个状态码：bit1 = 有报警，bit0 = E5CC 硬件报警 */
static u8 ui_status_code(void)
{
    u8 code = STATUS_NORMAL;

    if (app_alarm_any() != 0U) { code |= STATUS_ALARM; }
    if (app_alarm_e5() != 0U)  { code |= 1U; }

    return code;
}

static void ui_draw_status(void)
{
    char buf[24];
    u16  width;
    u8   code = ui_status_code();
    u16  bg   = ((code & STATUS_ALARM) != 0U) ? LCD_RED : LCD_DGRAY;

    if ((code & 1U) != 0U)          { strcpy(buf, "[ALARM] E5!"); }
    else if (code != STATUS_NORMAL) { strcpy(buf, "[ALARM]"); }
    else                            { strcpy(buf, "[NORMAL]"); }

    lcd_fill(0, STATUS_Y, (u16)(LCD_WIDTH - 1U), (u16)(STATUS_Y + 15U), bg);

    width = lcd_str_width(buf);
    lcd_show_string((u16)((LCD_WIDTH - width) / 2U), STATUS_Y, buf, LCD_WHITE, bg);
}

/* ---------------- 静态框架 ---------------- */

void app_ui_show_main(void)
{
    lcd_clear(LCD_BLACK);

    /* 标题栏 */
    lcd_fill(0, 0, LCD_WIDTH - 1, 15, LCD_NAVY);
    lcd_show_string(2, 0, "DINGXING", LCD_WHITE, LCD_NAVY);

    /* 左侧标签（固定不变，只画一次） */
    lcd_show_string(LABEL_X, ROW_TEMP,   "TEMP",   LCD_CYAN, LCD_BLACK);
    lcd_show_string(LABEL_X, ROW_SPEED,  "SPEED",  LCD_CYAN, LCD_BLACK);
    lcd_show_string(LABEL_X, ROW_PRESS,  "PRESS",  LCD_CYAN, LCD_BLACK);
    lcd_show_string(LABEL_X, ROW_POWER,  "POWER",  LCD_CYAN, LCD_BLACK);
    lcd_show_string(LABEL_X, ROW_STEAM,  "STEAM",  LCD_CYAN, LCD_BLACK);
    lcd_show_string(LABEL_X, ROW_ENERGY, "ENERGY", LCD_CYAN, LCD_BLACK);

    /* 底部状态条：先按当前状态画一次，并记下画的是哪一态 */
    ui_draw_status();
    s_status_code = ui_status_code();
}

void app_ui_init(void)
{
    lcd_init();
    app_ui_show_main();
}

/* ---------------- 动态数值 ---------------- */

void app_ui_refresh(void)
{
    char buf[20];

    /* 每一行按自己的报警位决定颜色：超限或所属从机掉线 -> 红，否则白。
     * 只改数值区颜色，标签保持青色，一眼能分出"是哪一项"和"哪一项坏了"。 */

    /* 1 温度：E5CC PV，寄存器已是 10 倍值 */
    ui_format_x10(buf, app_modbus_get_pv());
    ui_append_deg_c(buf);
    ui_draw_value(ROW_TEMP, buf,
                  (app_alarm_get(THR_IDX_TEMP) != 0U) ? LCD_RED : LCD_WHITE);

    /* 2 车速：PC3 ADC 换算值，本身已是 10 倍 */
    ui_format_x10(buf, (s16)app_speed_get_x10());
    ui_append(buf, " m/min");
    ui_draw_value(ROW_SPEED, buf,
                  (app_alarm_get(THR_IDX_SPEED) != 0U) ? LCD_RED : LCD_WHITE);

    /* 3 压力：寄存器 100 倍值（0.01MPa） */
    ui_format_x100(buf, app_modbus_get_press());
    ui_append(buf, " MPa");
    ui_draw_value(ROW_PRESS, buf,
                  (app_alarm_get(THR_IDX_PRESS) != 0U) ? LCD_RED : LCD_WHITE);

    /* 4 功率 */
    ui_format_x10(buf, (s16)app_modbus_get_power());
    ui_append(buf, " kW");
    ui_draw_value(ROW_POWER, buf,
                  (app_alarm_get(THR_IDX_POWER) != 0U) ? LCD_RED : LCD_WHITE);

    /* 5 蒸汽流量 */
    ui_format_x10(buf, (s16)app_modbus_get_steam());
    ui_append(buf, " t/h");
    ui_draw_value(ROW_STEAM, buf,
                  (app_alarm_get(THR_IDX_STEAM) != 0U) ? LCD_RED : LCD_WHITE);

    /* 6 累计能耗 */
    ui_format_x10(buf, (s16)app_modbus_get_energy());
    ui_append(buf, " kWh");
    ui_draw_value(ROW_ENERGY, buf,
                  (app_alarm_get(THR_IDX_ENERGY) != 0U) ? LCD_RED : LCD_WHITE);

    /* 标题栏中部：天气（温度 + 天气代码）。
     * 不显示中文现象是因为字库只有 ASCII，中文现象打在串口日志里。 */
    app_4g_get_weather(buf, (u16)sizeof(buf));
    lcd_fill(64, 0, 114, 15, LCD_NAVY);
    lcd_show_string(66, 0, buf, LCD_WHITE, LCD_NAVY);

    /* 标题栏右侧：基站时间 HH:MM。
     * 先清一小块底色再写字，否则 18:59 -> 19:00 时旧数字会留残影。 */
    app_4g_get_clock(buf, (u16)sizeof(buf));
    lcd_fill(112, 0, (u16)(LCD_WIDTH - 1), 15, LCD_NAVY);
    lcd_show_string(117, 0, buf, LCD_CYAN, LCD_NAVY);

    /* 底部状态条：只在状态变化时重画，正常运行时一次都不重画 */
    if (ui_status_code() != s_status_code)
    {
        ui_draw_status();
        s_status_code = ui_status_code();
    }
}

/* ==========================================================================
 * 阈值设置页
 *
 * 与主界面同布局，只把"实时值"换成"阈值上限"，选中行整行深蓝底反白。
 * 每次按键整页重画：软件 SPI 重画一屏约几十毫秒，人手按键远慢于此，
 * 换来的好处是光标移动时不会留下残影。
 * ========================================================================== */

static void ui_setting_row(u8 idx, u8 selected)
{
    char buf[12];
    u16  y     = (u16)(ROW_TEMP + (u16)idx * ROW_STEP);
    u16  fg    = (selected != 0U) ? LCD_WHITE : LCD_CYAN;
    u16  bg    = (selected != 0U) ? LCD_NAVY  : LCD_BLACK;
    u16  width;

    /* 整行填底色（不管选中与否）：这样不必先 lcd_clear 整屏，
     * 切页时就不会出现"先全黑再画"的中间黑屏 */
    lcd_fill(0, y, (u16)(LCD_WIDTH - 1U), (u16)(y + 15U), bg);

    lcd_show_string(LABEL_X, y, app_thr_name(idx), fg, bg);

    if (app_thr_is_x100(idx) != 0U) { ui_format_x100(buf, app_thr_get(idx)); }
    else                           { ui_format_x10(buf, app_thr_get(idx)); }

    width = lcd_str_width(buf);
    if ((u16)(VALUE_RIGHT - width) < VALUE_X_MIN) { return; }

    lcd_show_string((u16)(VALUE_RIGHT - width), y, buf, fg, bg);
}

void app_ui_show_setting(u8 cursor)
{
    char buf[12];
    u8   i;

    if (cursor >= THR_IDX_NUM)
    {
        cursor = 0;
    }

    /* 标题栏：左侧 SET LIMIT，右侧 当前项 / 总数 */
    lcd_fill(0, 0, LCD_WIDTH - 1, 15, LCD_NAVY);
    lcd_show_string(2, 0, "SET LIMIT", LCD_WHITE, LCD_NAVY);

    sprintf(buf, "%u/%u", (unsigned int)(cursor + 1U), (unsigned int)THR_IDX_NUM);
    lcd_show_string(132, 0, buf, LCD_CYAN, LCD_NAVY);

    for (i = 0; i < THR_IDX_NUM; i++)
    {
        ui_setting_row(i, (u8)((i == cursor) ? 1U : 0U));
    }

    /* 底部提示当前项的单位，改阈值时不用猜量纲 */
    lcd_fill(0, STATUS_Y, (u16)(LCD_WIDTH - 1U), (u16)(STATUS_Y + 15U), LCD_DGRAY);
    lcd_show_string(2, STATUS_Y, "UNIT", LCD_WHITE, LCD_DGRAY);
    lcd_show_string(42, STATUS_Y, app_thr_unit(cursor), LCD_YELLOW, LCD_DGRAY);
}
