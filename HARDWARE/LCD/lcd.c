#include "lcd.h"
#include "lcd_font.h"
#include "delay.h"

/* ============================ 引脚操作 ============================ */
#define LCD_CS_H()      GPIO_SetBits(GPIOB, GPIO_Pin_5)//片选
#define LCD_CS_L()      GPIO_ResetBits(GPIOB, GPIO_Pin_5)
#define LCD_DC_H()      GPIO_SetBits(GPIOB, GPIO_Pin_6)//数据/命令
#define LCD_DC_L()      GPIO_ResetBits(GPIOB, GPIO_Pin_6)
#define LCD_RES_H()     GPIO_SetBits(GPIOB, GPIO_Pin_7)//复位
#define LCD_RES_L()     GPIO_ResetBits(GPIOB, GPIO_Pin_7)
#define LCD_SDA_H()     GPIO_SetBits(GPIOB, GPIO_Pin_8)//数据线
#define LCD_SDA_L()     GPIO_ResetBits(GPIOB, GPIO_Pin_8)
#define LCD_SCLK_H()    GPIO_SetBits(GPIOB, GPIO_Pin_9)//时钟线
#define LCD_SCLK_L()    GPIO_ResetBits(GPIOB, GPIO_Pin_9)

/* ============================ 底层时序 ============================ */

static void lcd_gpio_init(void)
{
    GPIO_InitTypeDef gpio_cfg;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

    gpio_cfg.GPIO_Pin   = GPIO_Pin_5 | GPIO_Pin_6 | GPIO_Pin_7 |
                          GPIO_Pin_8 | GPIO_Pin_9;
    gpio_cfg.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio_cfg.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &gpio_cfg);

    LCD_CS_H();
    LCD_SCLK_L();
    LCD_DC_H();
}

/* 软件 SPI：高位先出，上升沿采样（ST7735 在 SCLK 上升沿锁存） */
static void lcd_write_byte(u8 data)
{
    u8 i;

    for (i = 0; i < 8; i++)
    {
        if ((data & 0x80) != 0) { LCD_SDA_H(); }
        else                      { LCD_SDA_L(); }
        data <<= 1;

        LCD_SCLK_H();
        LCD_SCLK_L();
    }
}

static void lcd_write_cmd(u8 cmd)
{
    LCD_CS_L();
    LCD_DC_L();
    lcd_write_byte(cmd);
    LCD_CS_H();
}

static void lcd_write_data(u8 data)
{
    LCD_CS_L();
    LCD_DC_H();
    lcd_write_byte(data);
    LCD_CS_H();
}

/* 设置显示窗口（含偏移），之后连续写的就是这块区域的像素 */
static void lcd_set_window(u16 x0, u16 y0, u16 x1, u16 y1)
{
    x0 += LCD_X_OFFSET;
    x1 += LCD_X_OFFSET;
    y0 += LCD_Y_OFFSET;
    y1 += LCD_Y_OFFSET;

    lcd_write_cmd(0x2A);                    /* 列地址 */
    lcd_write_data((u8)(x0 >> 8));
    lcd_write_data((u8)(x0 & 0xFF));
    lcd_write_data((u8)(x1 >> 8));
    lcd_write_data((u8)(x1 & 0xFF));

    lcd_write_cmd(0x2B);                    /* 行地址 */
    lcd_write_data((u8)(y0 >> 8));
    lcd_write_data((u8)(y0 & 0xFF));
    lcd_write_data((u8)(y1 >> 8));
    lcd_write_data((u8)(y1 & 0xFF));

    lcd_write_cmd(0x2C);                    /* 开始写显存 */
}

/* ============================ 初始化 ============================ */

void lcd_init(void)
{
    lcd_gpio_init();

    /* 硬件复位：低电平 20ms 足以让 ST7735 内部逻辑复位 */
    LCD_RES_L();
    delay_ms(20);
    LCD_RES_H();
    delay_ms(120);

    lcd_write_cmd(0x01);                    /* SWRESET */
    delay_ms(120);

    lcd_write_cmd(0x11);                    /* SLPOUT 退出睡眠 */
    delay_ms(120);

    lcd_write_cmd(0xB1);                    /* FRMCTR1 帧率 */
    lcd_write_data(0x01); lcd_write_data(0x2C); lcd_write_data(0x2D);

    lcd_write_cmd(0xB2);                    /* FRMCTR2 */
    lcd_write_data(0x01); lcd_write_data(0x2C); lcd_write_data(0x2D);

    lcd_write_cmd(0xB3);                    /* FRMCTR3 */
    lcd_write_data(0x01); lcd_write_data(0x2C); lcd_write_data(0x2D);
    lcd_write_data(0x01); lcd_write_data(0x2C); lcd_write_data(0x2D);

    lcd_write_cmd(0xB4);                    /* INVCTR */
    lcd_write_data(0x07);

    lcd_write_cmd(0xC0);                    /* PWCTR1 电源控制 */
    lcd_write_data(0xA2); lcd_write_data(0x02); lcd_write_data(0x84);

    lcd_write_cmd(0xC1);                    /* PWCTR2 */
    lcd_write_data(0xC5);

    lcd_write_cmd(0xC2);                    /* PWCTR3 */
    lcd_write_data(0x0A); lcd_write_data(0x00);

    lcd_write_cmd(0xC3);                    /* PWCTR4 */
    lcd_write_data(0x8A); lcd_write_data(0x2A);

    lcd_write_cmd(0xC4);                    /* PWCTR5 */
    lcd_write_data(0x8A); lcd_write_data(0xEE);

    lcd_write_cmd(0xC5);                    /* VMCTR1 VCOM */
    lcd_write_data(0x0E);

    lcd_write_cmd(0x20);                    /* INVOFF 关闭反显 */

    lcd_write_cmd(0x36);                    /* MADCTL 扫描方向 */
    lcd_write_data(LCD_MADCTL);

    lcd_write_cmd(0x3A);                    /* COLMOD：16 位 RGB565 */
    lcd_write_data(0x05);

    lcd_write_cmd(0x2A);                    /* 全屏列范围 */
    lcd_write_data(0x00); lcd_write_data(0x00);
    lcd_write_data(0x00); lcd_write_data(0x9F);      /* 159 */

    lcd_write_cmd(0x2B);                    /* 全屏行范围 */
    lcd_write_data(0x00); lcd_write_data(0x00);
    lcd_write_data(0x00); lcd_write_data(0x7F);      /* 127 */

    lcd_write_cmd(0xE0);                    /* 正极性 gamma */
    lcd_write_data(0x02); lcd_write_data(0x1C); lcd_write_data(0x07); lcd_write_data(0x12);
    lcd_write_data(0x37); lcd_write_data(0x32); lcd_write_data(0x29); lcd_write_data(0x2D);
    lcd_write_data(0x29); lcd_write_data(0x25); lcd_write_data(0x2B); lcd_write_data(0x39);
    lcd_write_data(0x00); lcd_write_data(0x01); lcd_write_data(0x03); lcd_write_data(0x10);

    lcd_write_cmd(0xE1);                    /* 负极性 gamma */
    lcd_write_data(0x03); lcd_write_data(0x1D); lcd_write_data(0x07); lcd_write_data(0x06);
    lcd_write_data(0x2E); lcd_write_data(0x2C); lcd_write_data(0x29); lcd_write_data(0x2D);
    lcd_write_data(0x2E); lcd_write_data(0x2E); lcd_write_data(0x37); lcd_write_data(0x3F);
    lcd_write_data(0x00); lcd_write_data(0x00); lcd_write_data(0x02); lcd_write_data(0x10);

    lcd_write_cmd(0x13);                    /* NORON 普通显示模式 */
    delay_ms(10);

    lcd_write_cmd(0x29);                    /* DISPON 开显示 */
    delay_ms(100);

    lcd_clear(LCD_BLACK);
}

/* ============================ 绘图 ============================ */

void lcd_fill(u16 x0, u16 y0, u16 x1, u16 y1, u16 color)
{
    u32 total;
    u8  hi = (u8)(color >> 8);
    u8  lo = (u8)(color & 0xFFU);

    if ((x0 >= LCD_WIDTH) || (y0 >= LCD_HEIGHT)) { return; }
    if (x1 >= LCD_WIDTH)  { x1 = LCD_WIDTH - 1; }
    if (y1 >= LCD_HEIGHT) { y1 = LCD_HEIGHT - 1; }
    if ((x0 > x1) || (y0 > y1)) { return; }

    lcd_set_window(x0, y0, x1, y1);

    total = (u32)(x1 - x0 + 1) * (u32)(y1 - y0 + 1);

    LCD_CS_L();
    LCD_DC_H();
    while (total > 0)
    {
        lcd_write_byte(hi);
        lcd_write_byte(lo);
        total--;
    }
    LCD_CS_H();
}

void lcd_clear(u16 color)
{
    lcd_fill(0, 0, LCD_WIDTH - 1, LCD_HEIGHT - 1, color);
}

void lcd_draw_point(u16 x, u16 y, u16 color)
{
    if ((x >= LCD_WIDTH) || (y >= LCD_HEIGHT)) { return; }

    lcd_set_window(x, y, x, y);
    LCD_CS_L();
    LCD_DC_H();
    lcd_write_byte((u8)(color >> 8));
    lcd_write_byte((u8)(color & 0xFF));
    LCD_CS_H();
}

void lcd_draw_rect(u16 x0, u16 y0, u16 x1, u16 y1, u16 color)
{
    lcd_fill(x0, y0, x1, y0, color);        /* 上 */
    lcd_fill(x0, y1, x1, y1, color);        /* 下 */
    lcd_fill(x0, y0, x0, y1, color);        /* 左 */
    lcd_fill(x1, y0, x1, y1, color);        /* 右 */
}

/* ============================ 字符 ============================ */

u8 lcd_show_char(u16 x, u16 y, u8 ch, u16 fg, u16 bg)
{
    u8 row, col;
    u8 width;
    u8 b0, b1, bit;
    u8 fg_hi = (u8)(fg >> 8);
    u8 fg_lo = (u8)(fg & 0xFF);
    u8 bg_hi = (u8)(bg >> 8);
    u8 bg_lo = (u8)(bg & 0xFF);

    if (ch == LCD_CHAR_DEGC)
    {
        width = 16;
    }
    else
    {
        width = 8;
        /* ASCII 字库只覆盖 0x20~0x7E，越界会读到数组外 */
        if ((ch < 0x20) || (ch > 0x7E)) { ch = (u8)'?'; }
    }

    if ((x + width > LCD_WIDTH) || (y + 16 > LCD_HEIGHT)) { return width; }

    lcd_set_window(x, y, (u16)(x + width - 1), (u16)(y + 15));

    LCD_CS_L();
    LCD_DC_H();

    for (row = 0; row < 16; row++)
    {
        if (ch == LCD_CHAR_DEGC)
        {
            b0 = LCD_GLYPH_DEGC[row * 2];
            b1 = LCD_GLYPH_DEGC[row * 2 + 1];
        }
        else
        {
            b0 = LCD_FONT_8X16[ch - 0x20][row];
            b1 = 0;
        }

        for (col = 0; col < width; col++)
        {
            if (col < 8) { bit = (u8)((b0 >> (7 - col)) & 0x01); }
            else          { bit = (u8)((b1 >> (15 - col)) & 0x01); }

            if (bit != 0)
            {
                lcd_write_byte(fg_hi);
                lcd_write_byte(fg_lo);
            }
            else
            {
                lcd_write_byte(bg_hi);
                lcd_write_byte(bg_lo);
            }
        }
    }

    LCD_CS_H();
    return width;
}

void lcd_show_string(u16 x, u16 y, const char *str, u16 fg, u16 bg)
{
    u16 cx = x;

    while (*str != '\0')
    {
        if ((u8)(*str) == LCD_CHAR_DEGC)
        {
            lcd_show_char(cx, y, LCD_CHAR_DEGC, fg, bg);
            cx = (u16)(cx + 16);
        }
        else
        {
            lcd_show_char(cx, y, (u8)(*str), fg, bg);
            cx = (u16)(cx + 8);
        }

        if (cx >= LCD_WIDTH) { break; }
        str++;
    }
}

u16 lcd_str_width(const char *str)
{
    u16 width = 0;

    while (*str != '\0')
    {
        if ((u8)(*str) == LCD_CHAR_DEGC) { width = (u16)(width + 16U); }
        else                             { width = (u16)(width + 8U); }
        str++;
    }

    return width;
}
