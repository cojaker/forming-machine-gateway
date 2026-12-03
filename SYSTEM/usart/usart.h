#ifndef __USART_H
#define __USART_H

#include "sys.h"
#include <stdio.h>

/* 调试串口 USART1：PA9(TX) / PA10(RX)，115200-8-N-1
 * 只做日志输出与 printf 重定向，不使能接收中断：
 *   1) 方案要求 USART1 仅承担日志与 printf 重定向
 *   2) RAM 只有 48KB，要留给 FreeModbus 与 4G 的收发缓冲
 */

void usart_init(u32 baudrate);

/* 向任意串口阻塞发送以 '\0' 结尾的字符串（不补 CRLF） */
void uart_send_string(USART_TypeDef *uart, const char *str);

#endif
