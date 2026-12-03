#ifndef __MODBUS_H
#define __MODBUS_H

#include "sys.h"

/* ==========================================================================
 * RS485 收发方向控制
 *   总线：UART4  PC10(TX) / PC11(RX)
 *   方向：PC8，高电平 = 发送，低电平 = 接收
 * RS485_TX_LEVEL 的含义：PC8 输出哪种电平代表发送
 *   1 = 高电平发送
 *   0 = 低电平发送（方向脚经反相驱动的板子）
 * ========================================================================== */

#define RS485_TX_LEVEL      1

#if (RS485_TX_LEVEL == 1)
  #define RS485_PIN_TO_TX()   GPIO_SetBits(GPIOC, GPIO_Pin_8)
  #define RS485_PIN_TO_RX()   GPIO_ResetBits(GPIOC, GPIO_Pin_8)
  #define RS485_IS_TX()       (GPIO_ReadOutputDataBit(GPIOC, GPIO_Pin_8) ? 1 : 0)
#else
  #define RS485_PIN_TO_TX()   GPIO_ResetBits(GPIOC, GPIO_Pin_8)
  #define RS485_PIN_TO_RX()   GPIO_SetBits(GPIOC, GPIO_Pin_8)
  #define RS485_IS_TX()       (GPIO_ReadOutputDataBit(GPIOC, GPIO_Pin_8) ? 0 : 1)
#endif

void rs485_init(void);      /* PC8 推挽输出，上电默认接收态 */
void rs485_tx_mode(void);   /* 切发送：置位后等 2us 让芯片驱动总线 */
void rs485_rx_mode(void);   /* 切接收：无延时，可在 TC 中断里直接调用 */

#endif
