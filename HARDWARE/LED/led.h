#ifndef __LED_H
#define __LED_H

#include "sys.h"

/* 告警 LED：PA6，推挽输出
 * 本板实测为低电平点亮。若你的板子是高电平点亮，
 * 只把下面 LED_ON / LED_OFF 里的 Reset/Set 对调即可，其余代码不用改。
 */
#define LED_ON()        GPIO_ResetBits(GPIOA, GPIO_Pin_6)
#define LED_OFF()       GPIO_SetBits(GPIOA, GPIO_Pin_6)

/* 电平翻转：读输出寄存器 ODR 后取反 */
#define LED_TOGGLE()                                                        \
    do                                                                      \
    {                                                                       \
        if (GPIO_ReadOutputDataBit(GPIOA, GPIO_Pin_6) != 0)                 \
        {                                                                   \
            LED_ON();                                                       \
        }                                                                   \
        else                                                                \
        {                                                                   \
            LED_OFF();                                                      \
        }                                                                   \
    } while (0)

void led_init(void);

#endif
