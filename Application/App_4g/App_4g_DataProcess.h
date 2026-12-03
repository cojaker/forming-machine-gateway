#ifndef __APP_4G_DATAPROCESS_H
#define __APP_4G_DATAPROCESS_H

#include "sys.h"

/* ==========================================================================
 * 4G 应用层：AT 状态机、MQTT 连接管理、物模型上报、天气与基站时间
 *
 * 三层分工（不要混）：
 *   驱动层  mod_4g_*   只负责收发字节、拼行，不知道 AT 命令是什么
 *   应用层  app_4g_*   只负责 AT 命令的先后顺序和状态迁移
 *   业务层  main.c     只看标志和状态，不碰任何 AT 细节
 *
 * 为什么要有状态机：
 *   模组是"发一条、等一条"的异步设备，TCP 连上不等于 MQTT 连上，
 *   MQTT 连上不等于订阅成功。任何一步失败都要能回到对应阶段重来，
 *   用枚举记状态比用一堆布尔标志清楚得多。
 * ========================================================================== */

/* ---------------- OneNET 设备三元组与服务器（改这里就能换设备） -------- */
/* 产品ID / 设备名称 / 访问令牌 / 天气 Key 属于凭据，不随仓库提交。
 * 首次编译前，把 App_secrets.example.h 复制成 App_secrets.h 并填好自己的值。 */
#include "App_secrets.h"

#define APP_4G_MQTT_SERVER      "mqtts.heclouds.com"
#define APP_4G_MQTT_PORT        1883       /* 明文端口，对应 MIPSTART */
#define APP_4G_MQTT_KEEPALIVE   60         /* 方案要求 60 秒；超 300 才需要 mode=1 */

/* ---------------- 超时与重试 ---------------- */
#define APP_4G_TMO_CONNECT_MS   15000      /* 等 CONNECT OK 的上限 */
#define APP_4G_TMO_CONNACK_MS   10000      /* 等 CONNACK OK 的上限 */
#define APP_4G_TMO_SUBACK_MS    5000       /* 等 SUBACK 的上限 */
#define APP_4G_TMO_PROMPT_MS    3000       /* 等 MPUBEX 的 '>' 提示符 */
#define APP_4G_TMO_PUBACK_MS    5000       /* 等上报结果 OK */
#define APP_4G_RETRY_MAX        3          /* 连续失败几次转 ERROR */

/* ---------------- 心知天气（心知免费版，必须用 http 不能 https） ----------------
 * 用裸 TCP（AT+CIPSTART）取，因为本版固件的 HTTP 栈起不来。
 * 报文自己拼 HTTP/1.0，取完立刻关掉这条 TCP，不影响 MQTT。 */
#define APP_4G_WX_HOST          "api.seniverse.com"
#define APP_4G_WX_PORT          80
/* 心知天气 API Key 见 App_secrets.h */
#define APP_4G_WX_CITY          "zhengzhou"

#define APP_4G_TMO_WX_CONN_MS   10000      /* 等 CONNECT OK */
#define APP_4G_TMO_WX_DATA_MS   8000       /* 等 HTTP 响应 */          /* 连续失败几次转 ERROR */

/* 连接状态：数值越大越接近可用 */
typedef enum
{
    APP_4G_STATE_IDLE = 0,      /* 上电，还没自检 */
    APP_4G_STATE_AT_OK,         /* AT 握手通过、回显已关 */
    APP_4G_STATE_NET_READY,     /* 已附着网络（CGATT=1） */
    APP_4G_STATE_MQTT_LINK,     /* 已发 MIPSTART，等 TCP 建立 */
    APP_4G_STATE_MQTT_READY,    /* CONNACK OK + SUBACK，可上报 */
    APP_4G_STATE_ERROR          /* 连续失败，等待冷却后重来 */
} app_4g_state_t;

/* 上电自检：AT 握手 -> 关回显 -> 查网络附着。阻塞，最长约 3 秒 */
void app_4g_init(void);

/* 主循环调用：非阻塞推进 MQTT 建链状态机 */
void app_4g_poll(void);

/* 查询当前连接状态 */
app_4g_state_t app_4g_get_state(void);

/* 是否已经可以上报（MQTT 会话建立且订阅成功） */
/* 请求刷新一次天气（裸 TCP 取心知）。只置标志，真正取数在 app_4g_poll 里 */
void app_4g_weather_request(void);

/* 取天气文本，形如 "9C W0"（温度 + 天气代码），未取到时输出 "--" */
void app_4g_get_weather(char *buf, u16 size);
/* 请求校时一次（AT+CCLK?）。只置标志，真正查询在 app_4g_poll 里做 */
void app_4g_time_request(void);

/* 取当前时间文本 "HH:MM"，未校到时间时输出 "--:--" */
void app_4g_get_clock(char *buf, u16 size);
/* 请求发一次物模型上报。只置标志，真正发送在 app_4g_poll 里，不阻塞调用者 */
void app_4g_report(void);
void app_4g_reply(const char *id_str);   /* 下发回执，走 set_reply 主题 */
u8 app_4g_is_ready(void);

#endif
