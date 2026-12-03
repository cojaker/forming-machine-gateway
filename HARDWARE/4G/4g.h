#ifndef __MOD_4G_H
#define __MOD_4G_H

#include "sys.h"

/* ==========================================================================
 * 4G 模组（Air780E）串口驱动：USART2 = PA2(TX) / PA3(RX)，115200-8-N-1
 *
 * 一、为什么单独占一个串口
 *     USART1 是调试口，只发不收；模组的 AT 应答和 URC 全从 USART2 进出。
 *     两条通道的缓冲必须彻底分开，否则 printf 的日志会把 AT 应答冲掉。
 *
 * 二、为什么接收走中断
 *     模组会主动吐 URC（RDY / CONNECT OK / CONNACK OK / +HTTPACTION ...），
 *     如果主循环轮询才去读，URC 会在两次轮询之间被下一个字节覆盖。
 *     中断里只做「取一个字节丢进环形缓冲」，组帧、匹配、解析全留给主循环，
 *     这和本工程「中断只置位，主循环消费」的规矩一致。
 *
 * 三、为什么要有行缓冲
 *     一帧 AT 应答可能被中断切成好几段。s_line 负责把碎片拼成完整一行，
 *     拼到 '\n' 才算一行结束，主循环拿到的永远是完整的字符串。
 * ========================================================================== */

#define MOD_4G_RX_BUF_SIZE      1024        /* 接收环形缓冲字节数 */
#define MOD_4G_LINE_MAX         384       /* 单行最大长度，AT 应答一般远小于此 */
#define MOD_4G_BAUDRATE         115200     /* 模组唤醒状态下的默认波特率 */

/* 初始化 USART2（PA2/PA3）+ 接收中断，清除全部缓冲 */
void mod_4g_init(u32 baudrate);

/* 原样发送字符串，不补回车换行 */
void mod_4g_send_string(const char *str);

/* 发送指定长度的裸字节，用于模组的数据模式（如 MPUBEX 的 JSON 报文） */
void mod_4g_send_bytes(const u8 *buf, u16 len);

/* 发送一条 AT 命令，自动补 "\r\n"（AT 命令必须以回车换行结尾） */
void mod_4g_send_cmd(const char *cmd);

/* 清空接收缓冲与行暂存，发新命令前调用，避免读到上一条的残留 */
void mod_4g_clear_rx(void);

/* 取一整行（已去掉 \r\n）。取到返回 1，没有完整行返回 0 */
u8 mod_4g_read_line(char *buf, u16 size);
/* 从环形缓冲直接取原始字节（不分行）。返回实际取到的字节数，0 表示暂无数据。
 * 为什么需要它：HTTP 响应体是一整段 JSON，结尾通常不带 "\r\n"，
 * 用 mod_4g_read_line 会永远等不到行结束，攒到超时都拿不到一行。 */
u16 mod_4g_read_raw(u8 *buf, u16 size);

/* 阻塞等待包含关键字的行。命中返回 1，超时返回 0 */
u8 mod_4g_wait_line(const char *keyword, u32 timeout_ms);

/* 阻塞等待 OK / ERROR。OK 返回 1，ERROR 或超时返回 0 */
u8 mod_4g_wait_ok(u32 timeout_ms);

#endif
