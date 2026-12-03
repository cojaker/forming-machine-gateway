#ifndef __LCD_H
#define __LCD_H

#include "sys.h"

/* ==========================================================================
 * 1.8 寸 ST7735 LCD（物理 128x160，横屏使用 160x128）
 *
 * 接口：4 线软件 SPI
 *   PB5 = CS    片选
 *   PB6 = DC    数据/命令选择：1=数据，0=命令
 *   PB7 = RES   复位
 *   PB8 = SDA   数据线（只写，不读）
 *   PB9 = SCLK  时钟（上升沿采样）
 *   背光 BL 直接接 3.3V，常亮，不占用 IO
 *
 * 为什么用软件 SPI 而不是硬件 SPI：
 *   这 5 个脚不是 SPI1/SPI2 的引脚组合，且屏幕只写不读，
 *   硬件 SPI 没有收益；bit-bang 时序完全可控，也便于逐位调试。
 * ========================================================================== */

#define LCD_WIDTH           160
#define LCD_HEIGHT          128

/* 若显示镜像或上下颠倒，只改这一个宏：
 *   0x60 = 横屏(MX|MV)  0xA0 = 横屏(MY|MV)  0x00 = 竖屏  0xC0 = 竖屏翻转 */
#define LCD_MADCTL          0x60

/* 部分 1.8 寸模块有 1~2 像素偏移，画面整体偏了再改这两个值 */
#define LCD_X_OFFSET        0
#define LCD_Y_OFFSET        0

/* RGB565 常用色 */
#define LCD_BLACK           0x0000
#define LCD_WHITE           0xFFFF
#define LCD_RED             0xF800
#define LCD_GREEN           0x07E0
#define LCD_BLUE            0x001F
#define LCD_YELLOW          0xFFE0
#define LCD_CYAN            0x07FF
#define LCD_MAGENTA         0xF81F
#define LCD_GRAY            0x8410
#define LCD_DGRAY           0x4208
#define LCD_NAVY            0x000F      /* 深蓝，标题栏背景 */
#define LCD_ORANGE          0xFD20

/* 特殊字形索引：摄氏度符号（16x16 自绘点阵，不在 ASCII 表内）
 * 只能追加，不能改写 ASCII 表，否则索引越界乱码。字符串里用 \x01 表示。 */
#define LCD_CHAR_DEGC       0x01

void lcd_init(void);
void lcd_clear(u16 color);

/* 填充矩形，坐标含端点 */
void lcd_fill(u16 x0, u16 y0, u16 x1, u16 y1, u16 color);

void lcd_draw_point(u16 x, u16 y, u16 color);
void lcd_draw_rect(u16 x0, u16 y0, u16 x1, u16 y1, u16 color);

/* 画一个字符：8x16 或 16x16（LCD_CHAR_DEGC），返回实际宽度 */
u8   lcd_show_char(u16 x, u16 y, u8 ch, u16 fg, u16 bg);

/* 画字符串，遇到 LCD_CHAR_DEGC 自动按 16 像素宽处理 */
void lcd_show_string(u16 x, u16 y, const char *str, u16 fg, u16 bg);

/* 计算字符串像素宽度（摄氏度按 16 算） */
u16  lcd_str_width(const char *str);

#endif
