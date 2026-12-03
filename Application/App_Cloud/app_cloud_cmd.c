#include "app_cloud_cmd.h"
#include "app_threshold.h"
#include "App_4g_DataProcess.h"
#include "App_FreeModbus_DataProcess.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ==========================================================================
 * 一、为什么给 cJSON 挂静态池分配器
 *
 * cJSON 默认用 malloc/free，而本工程启动文件的 Heap_Size 只有 0x200（512 字节）。
 * 解析一条下发报文要建立十几个节点，每个节点 64 字节上下，512 字节必然不够，
 * cJSON_Parse 会直接返回 NULL，表现为"下发永远解析失败"。
 *
 * 两个办法：改启动文件把堆加到 2KB，或者给 cJSON 换一套分配器。
 * 选后者，因为：
 *   1. 不动启动文件，不改变整个工程的堆区布局；
 *   2. 一次解析用一个池、用完整体重置，没有碎片，也不会解析几十次后突然失败；
 *   3. 池放在 .bss，占多少 RAM 一眼可见。
 * 代价：不能单独释放某一块。本模块每处理一条报文就整池重置，够用。
 * ========================================================================== */

#define CMD_POOL_SIZE    2048

__align(8) static u8 s_pool[CMD_POOL_SIZE];
static u32 s_pool_used = 0;

static void *cmd_pool_malloc(size_t size)
{
    void *p;

    /* 8 字节对齐：cJSON 节点里有 double，ARMCC 对 double 要求 8 字节对齐 */
    size = (size + 7) & ~(size_t)7;

    if ((s_pool_used + (u32)size) > CMD_POOL_SIZE)
    {
        return 0;                   /* 池不够：cJSON 会给 NULL，由调用者判空 */
    }

    p = (void *)&s_pool[s_pool_used];
    s_pool_used += (u32)size;

    return p;
}

static void cmd_pool_free(void *ptr)
{
    (void)ptr;                      /* 不逐块回收，整池在每条报文前重置 */
}

static void cmd_pool_reset(void)
{
    s_pool_used = 0;
}

void app_cmd_init(void)
{
    cJSON_Hooks hooks;

    hooks.malloc_fn = cmd_pool_malloc;
    hooks.free_fn   = cmd_pool_free;
    cJSON_InitHooks(&hooks);

    s_pool_used = 0;
}

/* ==========================================================================
 * 二、写队列
 *
 * 一条下发最多改 5 个寄存器（车速不写）。FreeModbus 主机一次只能挂一个请求，
 * 所以排队逐个写；同一寄存器被重复下发时覆盖旧值，只写最后一次。
 * ========================================================================== */

#define CMD_QUEUE_MAX    6
#define CMD_NO_SLAVE     0xFF

typedef struct
{
    u8  idx;        /* 参数索引，仅用于打印 */
    u8  slave;      /* 从机下标 0~2 */
    u8  reg;        /* 寄存器下标 0~3，对应 40001~40004 */
    u16 value;      /* 已换算成寄存器原值的定点数 */
} cmd_write_t;

static cmd_write_t s_queue[CMD_QUEUE_MAX];
static u8 s_q_total = 0;
static u8 s_q_pos   = 0;

/* 参数 -> 目标从机 / 寄存器 / 换算倍数。顺序与阈值表、界面 6 行一致。 */
typedef struct
{
    const char *key;    /* 云端下发的属性标识符 */
    u8   idx;           /* 参数索引 */
    u8   slave;         /* 0~2；CMD_NO_SLAVE 表示不写从机 */
    u8   reg;
    u8   x100;          /* 1 = 值乘 100，0 = 乘 10 */
} cmd_map_t;

static const cmd_map_t s_map[] =
{
    { "temp",     THR_IDX_TEMP,   0,          0, 0 },
    { "speed",    THR_IDX_SPEED,  CMD_NO_SLAVE, 0, 0 },
    { "pressure", THR_IDX_PRESS,  1,          0, 1 },
    { "power",    THR_IDX_POWER,  2,          0, 0 },
    { "steam",    THR_IDX_STEAM,  2,          1, 0 },
    { "energy",   THR_IDX_ENERGY, 2,          2, 0 }
};

#define CMD_MAP_NUM    ((u8)(sizeof(s_map) / sizeof(s_map[0])))

static void cmd_queue_push(u8 idx, u8 slave, u8 reg, u16 value)
{
    u8 i;

    /* 未执行的项里已有同一寄存器 -> 覆盖成最新值 */
    for (i = s_q_pos; i < s_q_total; i++)
    {
        if ((s_queue[i].slave == slave) && (s_queue[i].reg == reg))
        {
            s_queue[i].value = value;
            s_queue[i].idx   = idx;
            return;
        }
    }

    if (s_q_total >= CMD_QUEUE_MAX)
    {
        return;
    }

    s_queue[s_q_total].idx   = idx;
    s_queue[s_q_total].slave = slave;
    s_queue[s_q_total].reg   = reg;
    s_queue[s_q_total].value = value;
    s_q_total++;
}

u8 app_cmd_pending(void)
{
    return (u8)(s_q_total - s_q_pos);
}

/* ==========================================================================
 * 三、下发报文解析
 * ========================================================================== */

static void cmd_handle_payload(const char *payload)
{
    cJSON *root;
    cJSON *id_item;
    cJSON *params;
    cJSON *node;
    cJSON *val;
    char   id_str[24];
    u8     i;
    u8     hit = 0;

    cmd_pool_reset();

    root = cJSON_Parse(payload);
    if (root == 0)
    {
        printf("[CMD ] 报文不是合法 JSON，丢弃\r\n");
        return;
    }

    /* 特征 2/3：必须同时有 id 和 params，缺一个就按噪声处理。
     * 平台下发的报文一定带这两个字段；模组的回声、残留 URC 则没有。 */
    id_item = cJSON_GetObjectItem(root, "id");
    params  = cJSON_GetObjectItem(root, "params");

    if ((id_item == 0) || (params == 0))
    {
        printf("[CMD ] 缺 id 或 params，判为噪声\r\n");
        cJSON_Delete(root);
        return;
    }

    /* id 可能是字符串（平台下发）也可能是数字（少数版本），两种都要能取 */
    if (cJSON_IsString(id_item) != 0 && id_item->valuestring != 0)
    {
        snprintf(id_str, sizeof(id_str), "%s", id_item->valuestring);
    }
    else if (cJSON_IsNumber(id_item) != 0)
    {
        snprintf(id_str, sizeof(id_str), "%d", (int)id_item->valueint);
    }
    else
    {
        snprintf(id_str, sizeof(id_str), "0");
    }

    for (i = 0; i < CMD_MAP_NUM; i++)
    {
        s32    raw;
        double d;

        node = cJSON_GetObjectItem(params, s_map[i].key);
        if (node == 0)
        {
            continue;               /* 这次没下发这一项，跳过 */
        }

        /* 标准格式 {"temp":{"value":25.0}}；也兼容简写 {"temp":25.0} */
        val = cJSON_GetObjectItem(node, "value");
        if (val == 0)
        {
            val = node;
        }

        if (cJSON_IsNumber(val) == 0)
        {
            printf("[CMD ] %s 不是数字，跳过\r\n", s_map[i].key);
            continue;
        }

        /* 云端是浮点，寄存器是定点：乘 10 或乘 100，四舍五入取整。
         * 例如 25.0 -> 250（0.1℃），0.85 -> 85（0.01MPa）。 */
        d = val->valuedouble;
        d = d * ((s_map[i].x100 != 0) ? 100.0 : 10.0);

        raw = (s32)((d >= 0.0) ? (d + 0.5) : (d - 0.5));

        if (raw < 0)
        {
            raw = 0;
        }
        if (raw > 65535)
        {
            raw = 65535;
        }

        hit++;

        if (s_map[i].slave == CMD_NO_SLAVE)
        {
            /* 车速：本体是 PLC 输出的 0~10V 模拟量，MCU 这边物理上改不了。
             * 收到就认账（回执照发），但不写任何从机，也不去改 ADC 的显示值——
             * 硬改会让滑动均值滤波失真，下一秒又被真实采样覆盖。 */
            /* 注意不要用 %.1f：浮点格式符会把整个浮点 printf 支持链拉进来，
             * 和 __use_no_semihosting 冲突（链接报 L6915E）。
             * 这里先乘 10 转成整数，按定点打印。 */
            printf("[CMD ] 车速 %d 不写入：该值由 PLC 模拟量决定\r\n",
                   (int)(val->valuedouble * 10.0));
        }
        else
        {
            cmd_queue_push(s_map[i].idx, s_map[i].slave, s_map[i].reg, (u16)raw);
            printf("[CMD ] 待写: %-8s -> 从机%u 寄存器%u 值=%u\r\n",
                   s_map[i].key, (unsigned int)(s_map[i].slave + 1),
                   (unsigned int)(s_map[i].reg + 1), (unsigned int)raw);
        }
    }

    if (hit == 0)
    {
        printf("[CMD ] params 里没有可识别的属性\r\n");
    }

    /* 先回执：报文已收到且解析通过，就告诉平台成功。
     * 写寄存器在后面的 app_cmd_poll 里做，失败只打告警、不改回执—— */
    app_4g_reply(id_str);
    printf("[CMD ] 已排回执 id=%s 待写=%u 项\r\n", id_str, (unsigned int)app_cmd_pending());

    /* 池分配器下这步是空操作，但语义上必须调，将来换成 malloc 也不会漏 */
    cJSON_Delete(root);
}

void app_cmd_on_line(const char *line)
{
    const char *p;
    const char *comma1;
    const char *comma2;
    char  topic[96];
    u16   tlen;

    p = strstr(line, "+MSUB:");
    if (p == 0)
    {
        return;                     /* 不是订阅消息，交给别的模块 */
    }

    p += 6;
    while (*p == ' ')
    {
        p++;
    }

    /* topic 里不含逗号，所以第一个逗号之前就是主题 */
    comma1 = strchr(p, ',');
    if (comma1 == 0)
    {
        return;
    }

    tlen = (u16)(comma1 - p);
    if (tlen >= (u16)sizeof(topic))
    {
        tlen = (u16)(sizeof(topic) - 1);
    }
    memcpy(topic, p, tlen);
    topic[tlen] = '\0';

    /* 特征 1：主题必须是属性设置。用 strstr 不用全等，
     * 因为不同固件对 topic 加不加引号不一致。 */
    if (strstr(topic, "thing/property/set") == 0)
    {
        return;
    }

    /* 别把自己的回执当成下发：set_reply 里也含 "thing/property/set" 片段 */
    if (strstr(topic, "set_reply") != 0)
    {
        return;
    }

    /* 第二个逗号之后是载荷；长度字段可能是 "27" 也可能是 "27 byte"，
     * 两种都不影响——我们不依赖它，直接用逗号定位。 */
    comma2 = strchr(comma1 + 1, ',');
    if (comma2 == 0)
    {
        return;
    }

    printf("[CMD ] 收到下发: %s\r\n", line);
    cmd_handle_payload(comma2 + 1);
}

/* ==========================================================================
 * 四、执行写队列
 *
 * 每轮主循环只写一项：单次写最坏阻塞 200ms（等从机应答），
 * 5 项一次写完会让 500ms 的轮询节拍错乱，分批做就不会。
 * ========================================================================== */

void app_cmd_poll(void)
{
    cmd_write_t w;
    u8 err;

    if (s_q_pos >= s_q_total)
    {
        return;
    }

    w = s_queue[s_q_pos];
    s_q_pos++;

    err = app_modbus_write_reg(w.slave, w.reg, w.value);

    if (err == 0)
    {
        printf("[CMD ] 写入成功: %s = %u (从机%u 寄存器%u)\r\n",
               app_thr_name(w.idx), (unsigned int)w.value,
               (unsigned int)(w.slave + 1), (unsigned int)(w.reg + 1));
    }
    else
    {
        /* 写失败只告警，不回滚已经发出去的回执：
         * 回执表示"指令已收到并受理"，与"从机写入成功"是两件事。 */
        printf("[CMD ] 写入失败: %s 从机%u 寄存器%u err=%u\r\n",
               app_thr_name(w.idx), (unsigned int)(w.slave + 1),
               (unsigned int)(w.reg + 1), (unsigned int)err);
    }

    if (s_q_pos >= s_q_total)
    {
        s_q_pos   = 0;
        s_q_total = 0;
    }
}
