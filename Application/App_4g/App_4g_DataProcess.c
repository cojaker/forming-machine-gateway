#include "App_4g_DataProcess.h"
#include "4g.h"
#include "app_com_tim.h"
#include "delay.h"
#include "app_speed.h"
#include "App_FreeModbus_DataProcess.h"
#include "app_cloud_cmd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ==========================================================================
 * 4G 应用层：上电自检 + MQTT 建链 + 物模型上报 + 天气与校时
 *
 * 一、上电自检
 *     AT -> ATE0 -> AT+CGATT?
 *     这三步不依赖云端参数，用来单独验证"串口通不通、卡在不在、网附没附"。
 *
 * 二、MQTT 建链（完全非阻塞）
 *     MCONFIG -> MIPSTART -> MCONNECT -> MSUB
 *     MIPSTART 要等 3~10 秒才有 CONNECT OK，写成阻塞等待会让 Modbus 轮询
 *     和屏幕刷新一起卡住。所以拆成若干步骤，每轮主循环只读一行、判一次超时。
 *
 * 三、上报（也是非阻塞）
 *     方案原文写 AT+MPUB，但报文塞在命令行里 6 个属性约 340 字符，
 *     实测超过模组命令行长度上限，会返回 +CME ERROR: 767 并把协议栈刷死。
 *     这里改用手册 16.5 的 AT+MPUBEX：命令行只带主题和报文长度，
 *     报文在 '>' 提示符之后单独发，长度不受命令行限制，语义完全等价。
 *
 * 四、天气（裸 TCP）
 *     本版固件的 HTTP 栈起不来（AT+HTTPINIT 干净复位后仍 ERROR），
 *     所以改用手册 12.9/12.14 的 AT+CIPSTART + AT+CIPSEND 自己发 HTTP 报文。
 *     已实测：MQTT 连着时再开一条 TCP 仍然 CONNECT OK，两者互不影响，
 *     所以天气取完立刻 CIPCLOSE 自己这条，不碰 MQTT。
 *
 * 五、失败分层
 *     ERROR 状态必须区分两种失败，否则会跳过握手直接去连 MQTT：
 *       模组没应答     -> s_modem_ok = 0，只重试 AT 握手
 *       握手过但连不上 -> s_modem_ok = 1，重新建链
 *     MQTT 连续失败 3 次转 ERROR，冷却 5 秒再来。
 *     天气失败不参与这个计数——它只是附加功能，不能拖垮主链路。
 * ========================================================================== */

/* 内部步骤，比对外状态更细：对外只需要知道"能不能上报" */
typedef enum
{
    APP_4G_STEP_IDLE = 0,       /* 空闲 */
    APP_4G_STEP_WAIT_CONNECT,   /* 已发 MIPSTART，等 CONNECT OK */
    APP_4G_STEP_WAIT_CONNACK,   /* 已发 MCONNECT，等 CONNACK OK */
    APP_4G_STEP_WAIT_SUBACK,    /* 已发 MSUB，等 SUBACK */
    APP_4G_STEP_WAIT_PROMPT,    /* 已发 MPUBEX 命令行，等 '>' 提示符 */
    APP_4G_STEP_WAIT_PUBACK,    /* 已发 JSON 报文，等 OK */
    APP_4G_STEP_WX_CONNECT,     /* 已发 CIPSTART，等 CONNECT OK */
    APP_4G_STEP_WX_PROMPT,      /* 已发 CIPSEND，等 '>' 提示符 */
    APP_4G_STEP_WX_DATA,        /* 已发 HTTP 报文，等响应 */
    APP_4G_STEP_WX_CLOSE        /* 已发 CIPCLOSE，等 OK */
} app_4g_step_t;

static app_4g_state_t s_state      = APP_4G_STATE_IDLE;
static app_4g_step_t  s_step       = APP_4G_STEP_IDLE;
static u32            s_step_tick  = 0;     /* 本步骤开始时刻 */
static u32            s_retry_tick = 0;     /* 允许下次重试的最早时刻 */
static u8             s_fail_cnt   = 0;     /* 连续失败次数 */
static u8             s_modem_ok   = 0;     /* AT 握手是否成功过（区分两种失败） */

static u8             s_pub_req    = 0;     /* 主循环置位：请求发一次上报 */
static u8             s_reply_req  = 0;     /* 收到下发：请求先发回执 */
static u16            s_pub_id     = 0;     /* 报文 id，每条自增 */

/* 校时：CCLK 只在 5 分钟周期取一次，中间靠 1ms 节拍推算，
 * 否则显示的时间会 5 分钟才跳一次。 */
static u8  s_time_req        = 0;
static u8  s_clock_valid     = 0;
static u32 s_clock_base_tick = 0;
static u32 s_clock_base_sec  = 0;   /* 校时那一刻的"当天秒数" */

/* 天气：取到后一直保留，5 分钟刷新一次 */
static u8  s_wx_req   = 0;
static u8  s_wx_valid = 0;
static s16 s_wx_temp  = 0;
static s16 s_wx_code  = 0;

static char s_line[384];                    /* 读到的单行 URC / HTTP 响应行 */
static char s_cmd[288];                     /* 拼出来的 AT 命令（MCONFIG 最长） */
static char s_json[224];                    /* 上报报文 */
static u16  s_json_len = 0;
static u8   s_tx_kind  = 0;              /* 0=属性上报 post  1=下发回执 set_reply */

static char s_http[192];                    /* 天气的 HTTP 请求报文 */
static u16  s_http_len = 0;
static char s_wx_buf[768];                  /* 天气响应累计缓冲（按字节，不按行） */
static u16  s_wx_len = 0;

/* 数值格式化：定点整数 -> "123.4" / "0.85"（全程不引浮点库）                  */

static void fmt_x10(char *buf, s16 value)
{
    if (value < 0)
    {
        sprintf(buf, "-%d.%d", (int)((-value) / 10), (int)((-value) % 10));
    }
    else
    {
        sprintf(buf, "%d.%d", (int)(value / 10), (int)(value % 10));
    }
}

static void fmt_x100(char *buf, s16 value)
{
    if (value < 0)
    {
        sprintf(buf, "-%d.%02d", (int)((-value) / 100), (int)((-value) % 100));
    }
    else
    {
        sprintf(buf, "%d.%02d", (int)(value / 100), (int)(value % 100));
    }
}

/* 基础动作 */

static u8 at_cmd_ok(const char *cmd, u32 timeout_ms)
{
    mod_4g_clear_rx();
    mod_4g_send_cmd(cmd);

    return mod_4g_wait_ok(timeout_ms);
}

/* 读一行并检查关键字，命中时整行留在 out 里（查询类命令需要拿到内容） */
static u8 wait_line_into(const char *keyword, char *out, u16 size, u32 timeout_ms)
{
    u32 waited = 0;

    while (waited < timeout_ms)
    {
        if (mod_4g_read_line(out, size) == 0)
        {
            delay_ms(1);
        }
        else if (strstr(out, keyword) != 0)
        {
            return 1;
        }

        waited++;
    }

    return 0;
}

/* AT 握手 + 关回显。
 * retry_max 由调用者给：上电时给 6 次（3 秒，等模组吐 RDY），
 * 后续重试给 2 次（1 秒），避免每次重试都卡住主循环 3 秒。
 * 返回 1 表示模组活着。 */
static u8 modem_handshake(u8 retry_max)
{
    u8 retry;

    for (retry = 0; retry < retry_max; retry++)
    {
        if (at_cmd_ok("AT", 500) != 0)
        {
            printf("[4G  ] AT 握手通过（第 %u 次尝试）\r\n", (unsigned int)(retry + 1));

            /* 关回显：之后日志里只留模组的真实应答，不再有自己发的命令 */
            (void)at_cmd_ok("ATE0", 1000);
            return 1;
        }
    }

    printf("[4G  ] AT 无应答：查 PA2<->RXD / PA3<->TXD 是否交叉、"
           "115200-8-N-1、PIN100 是否接地\r\n");
    return 0;
}

/* 查网络附着：+CGATT: 1 表示已附着。返回 1 表示已附着 */
static u8 modem_check_net(void)
{
    mod_4g_clear_rx();
    mod_4g_send_cmd("AT+CGATT?");

    return mod_4g_wait_line("+CGATT: 1", 2000);
}

/* -------------------------------------------------------------------------- */
/* 校时                                                                        */
/* -------------------------------------------------------------------------- */

/* 解析 +CCLK: "26/11/26,19:53:04+32"，只取时分秒。
 * 末尾 +32 是时区，单位是四分之一小时：32 x 15min = 8 小时，即东八区。
 * 模组给的已经是本地时间，所以这里绝不能再加 8 小时，否则屏幕会快 8 小时。 */
static void clock_parse(const char *line)
{
    const char *p;
    u16 h;
    u16 m;
    u16 s;

    p = strchr(line, ',');
    if (p == 0)
    {
        return;
    }
    p++;

    if ((p[0] < '0') || (p[0] > '9'))
    {
        return;
    }

    h = (u16)((p[0] - '0') * 10 + (p[1] - '0'));
    m = (u16)((p[3] - '0') * 10 + (p[4] - '0'));
    s = (u16)((p[6] - '0') * 10 + (p[7] - '0'));

    if ((h > 23) || (m > 59) || (s > 59))
    {
        return;
    }

    s_clock_base_sec  = (u32)h * 3600 + (u32)m * 60 + (u32)s;
    s_clock_base_tick = g_sys_tick_ms;
    s_clock_valid     = 1;
}

void app_4g_time_request(void)
{
    s_time_req = 1;
}

void app_4g_get_clock(char *buf, u16 size)
{
    u32 total;
    u16 h;
    u16 m;

    if (s_clock_valid == 0)
    {
        snprintf(buf, size, "--:--");
        return;
    }

    /* 5 分钟才校一次，中间用 1ms 节拍往前推秒，避免时间停住不动 */
    total = s_clock_base_sec + ((g_sys_tick_ms - s_clock_base_tick) / 1000);
    total = total % 86400;

    h = (u16)(total / 3600);
    m = (u16)((total / 60) % 60);

    snprintf(buf, size, "%02u:%02u", (unsigned int)h, (unsigned int)m);
}

/* 天气*/

/* 从一行里抠出 temperature 和 code。
 * 心知返回体形如：
 *   {"results":[{"location":{...},"now":{"text":"晴","code":"0","temperature":"9"},...}]}
 * 这里只认 now 里的两个字段，其余一律不管。 */
static u8 weather_parse_line(const char *line)
{
    const char *p;

    /* 容错取值：不假设冒号后面紧跟引号，也不假设中间没有空格。
     * 服务器格式稍有差异（"temperature":"9" 还是 "temperature": "9"）
     * 都能取到，避免因为一个空格把整条链路判死。 */
    p = strstr(line, "\"temperature\"");
    if (p == 0)
    {
        return 0;
    }
    p = strchr(p, ':');
    if (p == 0)
    {
        return 0;
    }
    p++;
    while ((*p == ' ') || (*p == '\t') || (*p == '\"'))
    {
        p++;
    }
    s_wx_temp = (s16)atoi(p);

    p = strstr(line, "\"code\"");
    if (p == 0)
    {
        return 0;
    }
    p = strchr(p, ':');
    if (p == 0)
    {
        return 0;
    }
    p++;
    while ((*p == ' ') || (*p == '\t') || (*p == '\"'))
    {
        p++;
    }
    s_wx_code = (s16)atoi(p);

    s_wx_valid = 1;
    return 1;
}

/* 天气任一步失败：只清天气自己这条 TCP，不碰 MQTT */
static void weather_abort(const char *reason)
{
    printf("[WX  ] %s，本次放弃\r\n", reason);

    mod_4g_clear_rx();
    mod_4g_send_cmd("AT+CIPCLOSE");         /* 没连上时回 ERROR，不用管 */

    s_wx_req = 0;
    s_step   = APP_4G_STEP_IDLE;
}

/* 发 CIPSTART，开始取天气 */
static void weather_begin(void)
{
    mod_4g_clear_rx();
    s_wx_len = 0;                           /* 新一轮取天气，清掉上一轮残留 */
    s_wx_buf[0] = '\0';                   /* 首字节清空，防止打日志时带出上一轮残留 */
    snprintf(s_cmd, sizeof(s_cmd), "AT+CIPSTART=\"TCP\",\"%s\",%u",
             APP_4G_WX_HOST, (unsigned int)APP_4G_WX_PORT);
    mod_4g_send_cmd(s_cmd);

    s_step      = APP_4G_STEP_WX_CONNECT;
    s_step_tick = g_sys_tick_ms;
}

/* 取当前天气文本，形如 "9C W0"（温度 + 天气代码）。
 * 不显示中文是因为字库里没有中文字模；完整的中文现象打在串口日志里。 */
void app_4g_get_weather(char *buf, u16 size)
{
    if (s_wx_valid == 0)
    {
        snprintf(buf, size, "--");
        return;
    }

    snprintf(buf, size, "%dC W%d", (int)s_wx_temp, (int)s_wx_code);
}

/* MQTT */

/* 发 MCONFIG + MIPSTART，进入等 TCP 的状态 */
static void mqtt_begin(void)
{
    /* 建链前先确保模组处于"主动上报"模式。
     * 上电时 app_4g_init 里已经设过一次，这里再设一次是为了兜住一种情况：
     * 模组用独立电源供电，如果它单独重启（电源松动、电压跌落、看门狗），
     * MQTTMSGSET 会回到出厂默认值，而 MCU 完全不知道。
     * 那时云端下发只会吐 +MSUB:<store_addr>，报文留在模组缓存里，
     * MCU 拿不到，平台就报"设备响应超时"——和白天那个现象一模一样。
     * 每次建链多花几十毫秒，换掉这个只有现场才会遇到的坑。 */
    mod_4g_clear_rx();
    mod_4g_send_cmd("AT+MQTTMSGSET=0");
    (void)mod_4g_wait_ok(500U);

    snprintf(s_cmd, sizeof(s_cmd), "AT+MCONFIG=\"%s\",\"%s\",\"%s\"",
             APP_4G_DEVICE_NAME, APP_4G_PRODUCT_ID, APP_4G_MQTT_TOKEN);

    if (at_cmd_ok(s_cmd, 2000) == 0)
    {
        s_fail_cnt++;
        printf("[4G  ] MCONFIG 失败（连续 %u 次）\r\n", (unsigned int)s_fail_cnt);

        if (s_fail_cnt >= APP_4G_RETRY_MAX)
        {
            s_fail_cnt  = 0;
            s_state     = APP_4G_STATE_ERROR;
            s_step_tick = g_sys_tick_ms;
            return;
        }

        s_retry_tick = g_sys_tick_ms + 2000;
        return;
    }

    mod_4g_clear_rx();
    snprintf(s_cmd, sizeof(s_cmd), "AT+MIPSTART=\"%s\",%u",
             APP_4G_MQTT_SERVER, (unsigned int)APP_4G_MQTT_PORT);
    mod_4g_send_cmd(s_cmd);

    s_step      = APP_4G_STEP_WAIT_CONNECT;
    s_step_tick = g_sys_tick_ms;
    s_state     = APP_4G_STATE_MQTT_LINK;

    printf("[4G  ] 正在连接 %s:%u ...\r\n",
           APP_4G_MQTT_SERVER, (unsigned int)APP_4G_MQTT_PORT);
}

/* MQTT 建链或上报过程中任何一步失败都走这里 */
static void mqtt_fail(const char *reason)
{
    s_fail_cnt++;
    printf("[4G  ] %s（连续失败 %u 次）\r\n", reason, (unsigned int)s_fail_cnt);

    /* 把可能残留的会话放掉*/
    mod_4g_clear_rx();
    mod_4g_send_cmd("AT+MDISCONNECT");
    mod_4g_send_cmd("AT+MIPCLOSE");

    s_pub_req   = 0;
    s_step      = APP_4G_STEP_IDLE;
    s_step_tick = g_sys_tick_ms;

    if (s_fail_cnt >= APP_4G_RETRY_MAX)
    {
        s_fail_cnt = 0;
        s_state    = APP_4G_STATE_ERROR;
        printf("[4G  ] 连续失败 %u 次，冷却 5 秒后重来\r\n",
               (unsigned int)APP_4G_RETRY_MAX);
        return;
    }

    s_state      = APP_4G_STATE_NET_READY;
    s_retry_tick = g_sys_tick_ms + 2000;
}

/* 组 6 参数上报 JSON 到 s_json（只组装，不发送） */
static void report_build(void)
{
    char s_temp[12];
    char s_speed[12];
    char s_press[12];
    char s_steam[12];
    char s_power[12];
    char s_energy[12];

    /* 小数位按方案要求：温度/车速/功率/蒸汽/能耗 1 位，压力 2 位 */
    fmt_x10(s_temp,   app_modbus_get_pv());
    fmt_x10(s_speed,  (s16)app_speed_get_x10());
    fmt_x100(s_press, app_modbus_get_press());
    fmt_x10(s_steam,  (s16)app_modbus_get_steam());
    fmt_x10(s_power,  (s16)app_modbus_get_power());
    fmt_x10(s_energy, (s16)app_modbus_get_energy());

    s_pub_id++;

    snprintf(s_json, sizeof(s_json),
             "{\"id\":\"%u\",\"version\":\"1.0\",\"params\":{"
             "\"temp\":{\"value\":%s},"
             "\"speed\":{\"value\":%s},"
             "\"pressure\":{\"value\":%s},"
             "\"steam\":{\"value\":%s},"
             "\"power\":{\"value\":%s},"
             "\"energy\":{\"value\":%s}}}",
             (unsigned int)s_pub_id,
             s_temp, s_speed, s_press, s_steam, s_power, s_energy);

    s_json_len = (u16)strlen(s_json);
    s_tx_kind  = 0;                     /* 0 = 属性上报 */

    /* 诊断日志：分组包原值和最终报文各打一行。
     * 原值正常而报文里是 0 -> 格式化或拼装问题；
     * 原值本身就是 0 -> 取数来源问题（Modbus 未被读到）。 */
    printf("[4G  ] 组包原值: pv=%d speed=%u press=%d steam=%u power=%u energy=%u\r\n",
           (int)app_modbus_get_pv(), (unsigned int)app_speed_get_x10(),
           (int)app_modbus_get_press(), (unsigned int)app_modbus_get_steam(),
           (unsigned int)app_modbus_get_power(), (unsigned int)app_modbus_get_energy());
    printf("[4G  ] 报文: %s\r\n", s_json);
}

/* 把 s_json 里的报文用 MPUBEX 两段式发出去：先发命令行，等 '>' 再发裸数据。
 * topic 由 s_tx_kind 决定：属性上报走 .../thing/property/post，
 * 下发回执走 .../thing/property/set_reply——这是 OneNET 物模型规定的两条通道，
 * 回执发错主题，平台就会一直显示"下发超时"。 */
static void mqtt_publish_begin(void)
{
    mod_4g_clear_rx();

    if (s_tx_kind == 1)
    {
        snprintf(s_cmd, sizeof(s_cmd),
                 "AT+MPUBEX=\"$sys/%s/%s/thing/property/set_reply\",0,0,%u",
                 APP_4G_PRODUCT_ID, APP_4G_DEVICE_NAME, (unsigned int)s_json_len);
    }
    else
    {
        snprintf(s_cmd, sizeof(s_cmd),
                 "AT+MPUBEX=\"$sys/%s/%s/thing/property/post\",0,0,%u",
                 APP_4G_PRODUCT_ID, APP_4G_DEVICE_NAME, (unsigned int)s_json_len);
    }

    mod_4g_send_cmd(s_cmd);

    s_step      = APP_4G_STEP_WAIT_PROMPT;
    s_step_tick = g_sys_tick_ms;
}

/* 让模组把订阅消息直接推到串口。
 *
 * 手册 16.9：AT+MQTTMSGSET=0 时 URC 是  +MSUB:<topic>,<len>,<message>（带报文）；
 *            AT+MQTTMSGSET=1 时 URC 是  +MSUB:<store_addr>（只给缓存编号 0~3），
 *            必须再发 AT+MQTTMSGGET 才把内容取出来。
 *
 * 如果停在缓存模式，平台下发会一直报"设备响应超时"：
 * 平台确实推了，模组也收了，但 MCU 永远看不到 JSON，
 * 因为 +MSUB: 0 里既没有 topic 也没有报文，解析函数直接返回。
 * 所以每次上电都显式设一次，不依赖模组默认值。 */
static void mqtt_msg_mode_set(void)
{
    /* 先查当前值，打出来 —— 排查时一眼能看出模组默认是哪种模式 */
    mod_4g_clear_rx();
    mod_4g_send_cmd("AT+MQTTMSGSET?");

    if (wait_line_into("+MQTTMSGSET:", s_line, (u16)sizeof(s_line), 800) != 0)
    {
        printf("[4G  ] 模组原消息模式: %s\r\n", s_line);
    }
    else
    {
        printf("[4G  ] 消息模式查询无应答（该固件可能不支持此命令）\r\n");
    }

    /* 0 = 收到消息立即把 topic 和报文一起推到串口 */
    mod_4g_clear_rx();
    mod_4g_send_cmd("AT+MQTTMSGSET=0");

    if (mod_4g_wait_ok(800) != 0)
    {
        printf("[4G  ] 已切到主动上报模式 MQTTMSGSET=0\r\n");
    }
    else
    {
        printf("[4G  ] 切换 MQTTMSGSET 失败，云端下发可能收不到\r\n");
    }
}

/* 上电自检*/

void app_4g_init(void)
{
    mod_4g_init(MOD_4G_BAUDRATE);

    /* 时间戳必须先落地，否则首次进 ERROR 时 (now - 0) 会直接判定"已冷却" */
    s_step_tick  = g_sys_tick_ms;
    s_retry_tick = g_sys_tick_ms;

    if (modem_handshake(6) == 0)
    {
        s_modem_ok = 0;
        s_state    = APP_4G_STATE_ERROR;
        return;
    }

    s_modem_ok = 1;
    s_state    = APP_4G_STATE_AT_OK;

    mqtt_msg_mode_set();            /* 必须在上报/订阅之前设好，否则收不到下发 */

    /* 上电先取一次天气和校一次时，否则要等满 5 分钟屏幕才有内容 */
    s_wx_req   = 1;
    /* 上电先校一次时，否则要等满 5 分钟才有时间显示 */
    s_time_req = 1;

    if (modem_check_net() != 0)
    {
        s_state      = APP_4G_STATE_NET_READY;
        s_retry_tick = g_sys_tick_ms;
        printf("[4G  ] 网络已附着（CGATT=1）\r\n");
    }
    else
    {
        printf("[4G  ] 网络未附着，稍后由主循环重试\r\n");
    }
}

/* 主循环调用：只置标志，真正的发送放在 poll 里，调用者不会被阻塞 */
void app_4g_report(void)
{
    s_pub_req = 1;
}
/* 下发回执：把 {"id":"xxx","code":200,"msg":"success"} 组好并排进发送队列。
 * 只置标志，真正的发送由 app_4g_poll 完成，调用者立即返回——
 * 因为回执要在写 Modbus 寄存器之前发出去，不能在这里阻塞。
 * 主题是 .../thing/property/set_reply，由 s_tx_kind=1 决定。 */
void app_4g_reply(const char *id_str)
{
    if (s_state != APP_4G_STATE_MQTT_READY)
    {
        return;                     /* 通道没通，回执发不出去，不硬等 */
    }

    s_json_len = (u16)snprintf(s_json, sizeof(s_json),
                               "{\"id\":\"%s\",\"code\":200,\"msg\":\"success\"}",
                               id_str);

    if (s_json_len >= (u16)sizeof(s_json))
    {
        s_json_len = (u16)(sizeof(s_json) - 1);
    }

    s_tx_kind   = 1;                /* 1 = 下发回执 */
    s_reply_req = 1;
}

void app_4g_weather_request(void)
{
    s_wx_req = 1;
}

/* 主循环：非阻塞推进建链、上报、天气、校时 */

void app_4g_poll(void)
{
    /* -------------------- 冷却期：按失败类型分别处理 -------------------- */
    if (s_state == APP_4G_STATE_ERROR)
    {
        if ((g_sys_tick_ms - s_step_tick) >= 5000)
        {
            s_step_tick = g_sys_tick_ms;

            if (s_modem_ok == 0)
            {
                /* 模组一直没应答：只重试握手，绝不去碰 MQTT 命令 */
                if (modem_handshake(2) != 0)
                {
                    s_modem_ok = 1;
                    s_state    = APP_4G_STATE_AT_OK;
                }
            }
            else
            {
                /* 握手过了、只是连不上：回网络就绪，重新建链 */
                s_state      = APP_4G_STATE_NET_READY;
                s_step       = APP_4G_STEP_IDLE;
                s_retry_tick = g_sys_tick_ms;
                printf("[4G  ] 冷却结束，重新建链\r\n");
            }
        }
        return;
    }

    /* -------------------- 未附着网络：每 5 秒重查一次 -------------------- */
    /* 不能一次失败就永久停住——基站注册慢、刚上电信号弱都会让 CGATT 短暂为 0。
     * 这里允许阻塞 1 秒，5 秒才一次，对 Modbus 500ms 轮询影响可忽略。 */
    if (s_state == APP_4G_STATE_AT_OK)
    {
        if ((g_sys_tick_ms - s_step_tick) >= 5000)
        {
            s_step_tick = g_sys_tick_ms;

            if (modem_check_net() != 0)
            {
                s_state      = APP_4G_STATE_NET_READY;
                s_retry_tick = g_sys_tick_ms;
                printf("[4G  ] 网络已附着（CGATT=1）\r\n");
            }
        }
        return;
    }

    /* -------------------- 消费下发 URC -------------------- */
    /* 空闲时每轮读一行交给指令模块。放在天气/校时/上报之前，
     * 是因为这几个动作都会 clear_rx，下发报文撞上就被清掉了。 */
    if ((s_state == APP_4G_STATE_MQTT_READY) && (s_step == APP_4G_STEP_IDLE))
    {
        if (mod_4g_read_line(s_line, (u16)sizeof(s_line)) != 0)
        {
            app_cmd_on_line(s_line);
        }
    }

    /* -------------------- 天气：5 分钟一次，优先级最高 -------------------- */
    /* 排在最前面是因为它要占一条额外 TCP，尽快做完尽快关掉，
     * 免得和 10 秒一次的上报抢时序。 */
    if ((s_state == APP_4G_STATE_MQTT_READY) &&
        (s_wx_req != 0) &&
        (s_step == APP_4G_STEP_IDLE))
    {
        weather_begin();
        return;
    }

    /* -------------------- 校时：5 分钟一次 -------------------- */
    if ((s_state == APP_4G_STATE_MQTT_READY) &&
        (s_time_req != 0) &&
        (s_step == APP_4G_STEP_IDLE))
    {
        s_time_req = 0;

        mod_4g_clear_rx();
        mod_4g_send_cmd("AT+CCLK?");

        if (wait_line_into("+CCLK:", s_line, (u16)sizeof(s_line), 2000) != 0)
        {
            clock_parse(s_line);
            printf("[4G  ] 基站时间已同步: %s\r\n", s_line);
        }
        else
        {
            printf("[4G  ] 取基站时间失败，下个周期重试\r\n");
        }
        return;
    }

    /* -------------------- 回执：收到下发后优先发 -------------------- */
    /* 排在 10 秒上报之前：平台等回执有几秒超时，回执晚于一次上报就可能超时，
     * 而少报一次数据对平台毫无影响。 */
    if ((s_state == APP_4G_STATE_MQTT_READY) &&
        (s_reply_req != 0) &&
        (s_step == APP_4G_STEP_IDLE))
    {
        s_reply_req = 0;
        mqtt_publish_begin();       /* 报文已由 app_4g_reply 组好 */
        return;
    }

    /* -------------------- 上报：10 秒一次 -------------------- */
    if ((s_state == APP_4G_STATE_MQTT_READY) &&
        (s_pub_req != 0) &&
        (s_step == APP_4G_STEP_IDLE))
    {
        s_pub_req = 0;
        report_build();             /* 先组包到 s_json */
        mqtt_publish_begin();       /* 再发 MPUBEX */
        return;
    }

    /* -------------------- 步骤机 -------------------- */
    switch (s_step)
    {
        /* 空闲：到点就开始建链 */
        case APP_4G_STEP_IDLE:
            if ((s_state == APP_4G_STATE_NET_READY) && (g_sys_tick_ms >= s_retry_tick))
            {
                mqtt_begin();
            }
            break;

        /* 等 TCP：CONNECT OK / CONNECT FAIL */
        case APP_4G_STEP_WAIT_CONNECT:
            if (mod_4g_read_line(s_line, (u16)sizeof(s_line)) != 0)
            {
                if (strstr(s_line, "CONNECT OK") != 0)
                {
                    mod_4g_clear_rx();
                    snprintf(s_cmd, sizeof(s_cmd), "AT+MCONNECT=1,%u",
                             (unsigned int)APP_4G_MQTT_KEEPALIVE);
                    mod_4g_send_cmd(s_cmd);

                    s_step      = APP_4G_STEP_WAIT_CONNACK;
                    s_step_tick = g_sys_tick_ms;
                    printf("[4G  ] TCP 已连，正在建立 MQTT 会话 ...\r\n");
                }
                else if ((strstr(s_line, "CONNECT FAIL") != 0) ||
                         (strstr(s_line, "ERROR") != 0))
                {
                    mqtt_fail("TCP 连接失败");
                }
            }
            else if ((g_sys_tick_ms - s_step_tick) >= APP_4G_TMO_CONNECT_MS)
            {
                mqtt_fail("TCP 连接超时");
            }
            break;

        /* 等会话：CONNACK OK / ERROR */
        case APP_4G_STEP_WAIT_CONNACK:
            if (mod_4g_read_line(s_line, (u16)sizeof(s_line)) != 0)
            {
                if (strstr(s_line, "CONNACK OK") != 0)
                {
                    mod_4g_clear_rx();
                    snprintf(s_cmd, sizeof(s_cmd),
                             "AT+MSUB=\"$sys/%s/%s/thing/property/set\",0",
                             APP_4G_PRODUCT_ID, APP_4G_DEVICE_NAME);
                    mod_4g_send_cmd(s_cmd);

                    s_step      = APP_4G_STEP_WAIT_SUBACK;
                    s_step_tick = g_sys_tick_ms;
                    printf("[4G  ] MQTT 会话已建立，正在订阅下发主题 ...\r\n");
                }
                else if (strstr(s_line, "ERROR") != 0)
                {
                    /* 九成是 token 过期或 clientid 被另一条连接占用 */
                    mqtt_fail("MQTT 鉴权失败");
                }
            }
            else if ((g_sys_tick_ms - s_step_tick) >= APP_4G_TMO_CONNACK_MS)
            {
                mqtt_fail("MQTT 会话超时");
            }
            break;

        /* 等订阅：SUBACK */
        case APP_4G_STEP_WAIT_SUBACK:
            if (mod_4g_read_line(s_line, (u16)sizeof(s_line)) != 0)
            {
                if (strstr(s_line, "SUBACK") != 0)
                {
                    s_state    = APP_4G_STATE_MQTT_READY;
                    s_step     = APP_4G_STEP_IDLE;
                    s_fail_cnt = 0;
                    printf("[4G  ] 订阅成功，云端通道就绪\r\n");
                }
            }
            else if ((g_sys_tick_ms - s_step_tick) >= APP_4G_TMO_SUBACK_MS)
            {
                mqtt_fail("订阅超时");
            }
            break;

        /* 等 '>' 提示符：收到后把 JSON 原样发出去（不加 \r\n） */
        case APP_4G_STEP_WAIT_PROMPT:
            if (mod_4g_read_line(s_line, (u16)sizeof(s_line)) != 0)
            {
                if (s_line[0] == '>')
                {
                    mod_4g_send_bytes((const u8 *)s_json, s_json_len);
                    s_step      = APP_4G_STEP_WAIT_PUBACK;
                    s_step_tick = g_sys_tick_ms;
                }
                else if (strstr(s_line, "ERROR") != 0)
                {
                    mqtt_fail("上报命令被拒");
                }
            }
            else if ((g_sys_tick_ms - s_step_tick) >= APP_4G_TMO_PROMPT_MS)
            {
                mqtt_fail("等提示符超时");
            }
            break;

        /* 等上报结果：qos=0 只回 OK，没有 PUBACK */
        case APP_4G_STEP_WAIT_PUBACK:
            if (mod_4g_read_line(s_line, (u16)sizeof(s_line)) != 0)
            {
                if (strcmp(s_line, "OK") == 0)
                {
                    s_pub_req  = 0;
                    s_step     = APP_4G_STEP_IDLE;
                    s_fail_cnt = 0;
                    /* 回执和上报共用这一条发送路径，靠 s_tx_kind 区分：
                     * 回执只有 37 字节，打成"上报成功"会让人误以为 6 参数上报
                     * 只有 37 字节，排查时白绕一圈。 */
                    printf("[4G  ] %s成功，%u 字节\r\n",
                           (s_tx_kind == 1U) ? "回执" : "上报",
                           (unsigned int)s_json_len);
                }
                else if (strstr(s_line, "ERROR") != 0)
                {
                    mqtt_fail("上报失败");
                }
            }
            else if ((g_sys_tick_ms - s_step_tick) >= APP_4G_TMO_PUBACK_MS)
            {
                mqtt_fail("上报超时");
            }
            break;

        /* ---------------- 天气：等 CIPSTART 的 CONNECT OK ---------------- */
        case APP_4G_STEP_WX_CONNECT:
            if (mod_4g_read_line(s_line, (u16)sizeof(s_line)) != 0)
            {
                if (strstr(s_line, "CONNECT OK") != 0)
                {
                    /* 自己拼 HTTP/1.0 请求。用 1.0 而不是 1.1，
                     * 是为了让服务器回完就断，不用处理分块传输。 */
                    snprintf(s_http, sizeof(s_http),
                             "GET /v3/weather/now.json?key=%s&location=%s"
                             "&language=zh-Hans&unit=c HTTP/1.0\r\n"
                             "Host: %s\r\n"
                             "Accept-Encoding: identity\r\n"
                             "\r\n",
                             APP_4G_WX_KEY, APP_4G_WX_CITY, APP_4G_WX_HOST);

                    s_http_len = (u16)strlen(s_http);

                    mod_4g_clear_rx();
                    snprintf(s_cmd, sizeof(s_cmd), "AT+CIPSEND=%u",
                             (unsigned int)s_http_len);
                    mod_4g_send_cmd(s_cmd);

                    s_step      = APP_4G_STEP_WX_PROMPT;
                    s_step_tick = g_sys_tick_ms;
                }
                else if ((strstr(s_line, "CONNECT FAIL") != 0) ||
                         (strstr(s_line, "ERROR") != 0))
                {
                    weather_abort("打开 TCP 失败");
                }
            }
            else if ((g_sys_tick_ms - s_step_tick) >= APP_4G_TMO_WX_CONN_MS)
            {
                weather_abort("打开 TCP 超时");
            }
            break;

        /* ---------------- 天气：等 '>' 后把 HTTP 报文发出去 ---------------- */
        case APP_4G_STEP_WX_PROMPT:
            if (mod_4g_read_line(s_line, (u16)sizeof(s_line)) != 0)
            {
                if (s_line[0] == '>')
                {
                    mod_4g_send_bytes((const u8 *)s_http, s_http_len);
                    s_step      = APP_4G_STEP_WX_DATA;
                    s_step_tick = g_sys_tick_ms;
                    printf("[WX  ] 已发出天气请求，等待响应 ...\r\n");
                }
                else if (strstr(s_line, "ERROR") != 0)
                {
                    weather_abort("CIPSEND 被拒");
                }
            }
            else if ((g_sys_tick_ms - s_step_tick) >= APP_4G_TMO_PROMPT_MS)
            {
                weather_abort("等 CIPSEND 提示符超时");
            }
            break;

        /* ---------------- 天气：收 HTTP 响应，边收边找 JSON ----------------
         * 不按行读：响应体最后一截没有 '\r\n'，按行会永远等不到行结束。
         * 改成把字节直接搬进 s_wx_buf，收到多少扫多少，命中就收工。
         * 超时按"静默 8 秒"算：只要还有新字节进来就重新计时。 */
        case APP_4G_STEP_WX_DATA:
        {
            u16 room;
            u16 got;

            room = (u16)(sizeof(s_wx_buf) - 1U - s_wx_len);
            if (room > 0U)
            {
                got = mod_4g_read_raw((u8 *)&s_wx_buf[s_wx_len], room);
                if (got > 0U)
                {
                    s_wx_len = (u16)(s_wx_len + got);
                    s_wx_buf[s_wx_len] = '\0';
                    s_step_tick = g_sys_tick_ms;    /* 还有数据进来，重新计时 */
                }
            }

            if ((s_wx_len > 0U) && (weather_parse_line(s_wx_buf) != 0))
            {
                printf("[WX  ] 天气: 代码=%d 气温=%dC（城市 %s）\r\n",
                       (int)s_wx_code, (int)s_wx_temp, APP_4G_WX_CITY);

                s_wx_req    = 0;
                s_step      = APP_4G_STEP_WX_CLOSE;
                s_step_tick = g_sys_tick_ms;

                mod_4g_clear_rx();
                mod_4g_send_cmd("AT+CIPCLOSE");
            }
            else if ((g_sys_tick_ms - s_step_tick) >= APP_4G_TMO_WX_DATA_MS)
            {
                weather_abort("等天气响应超时");
            }
            break;
        }

        /* ---------------- 天气：关掉这条 TCP，收尾 ---------------- */
        case APP_4G_STEP_WX_CLOSE:
            if (mod_4g_read_line(s_line, (u16)sizeof(s_line)) != 0)
            {
                if ((strcmp(s_line, "OK") == 0) ||
                    (strstr(s_line, "ERROR") != 0) ||
                    (strstr(s_line, "CLOSE") != 0))
                {
                    s_step = APP_4G_STEP_IDLE;
                }
            }
            else if ((g_sys_tick_ms - s_step_tick) >= 3000)
            {
                /* 关不掉也不影响，下个周期会重新 CIPSTART */
                s_step = APP_4G_STEP_IDLE;
            }
            break;

        default:
            s_step = APP_4G_STEP_IDLE;
            break;
    }
}

app_4g_state_t app_4g_get_state(void)
{
    return s_state;
}

u8 app_4g_is_ready(void)
{
    return (s_state == APP_4G_STATE_MQTT_READY) ? 1 : 0;
}
