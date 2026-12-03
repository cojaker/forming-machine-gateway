#include "app_threshold.h"

/* ==========================================================================
 * 阈值表
 *
 * 步进的选法：温度、压力用最小刻度（0.1C / 0.01MPa），因为这两个是工艺
 * 卡得最细的量；车速、功率、蒸汽、能耗用 1.0 一档——按 0.1 走要从 0 加到
 * 几十，得按几百下，实操不可用。
 *
 * 上限（max）比物模型的取值范围留了余量，防止用户把阈值调到根本达不到的
 * 数字，那样报警永远不会触发，等于没有保护。
 * ========================================================================== */

typedef struct
{
    s16 value;          /* 当前阈值（定点原值） */
    s16 def;            /* 出厂默认 */
    s16 min;            /* 下限 */
    s16 max;            /* 上限 */
    s16 step;           /* 每次按键的步进 */
} thr_item_t;

static thr_item_t s_thr[THR_IDX_NUM] =
{
    /* value  def   min    max   step */
    {   800,   800,    0,   3000,    1 },   /* 0 TEMP   x10  0.0~300.0C  步进 0.1 */
    {  1500,  1500,    0,   3000,   10 },   /* 1 SPEED  x10  0.0~300.0   步进 1.0 */
    {   120,   120,    0,  10000,   10 },   /* 2 PRESS  x100 0.00~100.00 步进 0.10 */
    {   300,   300,    0,   5000,   10 },   /* 3 POWER  x10  0.0~500.0   步进 1.0 */
    {    80,    80,    0,   3000,    1 },   /* 4 STEAM  x10  0.0~300.0   步进 0.1 */
    {  3000,  3000,    0,  30000,   10 }    /* 5 ENERGY x10  0.0~3000.0  步进 1.0 */
};

static const char *const s_thr_name[THR_IDX_NUM] =
{
    "TEMP", "SPEED", "PRESS", "POWER", "STEAM", "ENERGY"
};

static const char *const s_thr_unit[THR_IDX_NUM] =
{
    "C", "m/min", "MPa", "kW", "t/h", "kWh"
};

void app_thr_init(void)
{
    u8 i;

    for (i = 0; i < THR_IDX_NUM; i++)
    {
        s_thr[i].value = s_thr[i].def;
    }
}

s16 app_thr_get(u8 idx)
{
    if (idx >= THR_IDX_NUM)
    {
        return 0;
    }

    return s_thr[idx].value;
}

void app_thr_set(u8 idx, s16 value)
{
    if (idx >= THR_IDX_NUM)
    {
        return;
    }

    if (value < s_thr[idx].min) { value = s_thr[idx].min; }
    if (value > s_thr[idx].max) { value = s_thr[idx].max; }

    s_thr[idx].value = value;
}

void app_thr_step_up(u8 idx)
{
    s32 next;

    if (idx >= THR_IDX_NUM)
    {
        return;
    }

    /* 用 s32 中转：value + step 最大 30000+100，仍在 s16 范围内，
     * 但写成 s32 后不用担心日后把 max 调大时溢出。 */
    next = (s32)s_thr[idx].value + (s32)s_thr[idx].step;

    if (next > (s32)s_thr[idx].max) { next = (s32)s_thr[idx].max; }

    s_thr[idx].value = (s16)next;
}

void app_thr_step_down(u8 idx)
{
    s32 next;

    if (idx >= THR_IDX_NUM)
    {
        return;
    }

    next = (s32)s_thr[idx].value - (s32)s_thr[idx].step;

    if (next < (s32)s_thr[idx].min) { next = (s32)s_thr[idx].min; }

    s_thr[idx].value = (s16)next;
}

u8 app_thr_is_x100(u8 idx)
{
    return (idx == THR_IDX_PRESS) ? 1U : 0U;
}

s16 app_thr_step(u8 idx)
{
    if (idx >= THR_IDX_NUM)
    {
        return 0;
    }

    return s_thr[idx].step;
}

const char *app_thr_name(u8 idx)
{
    if (idx >= THR_IDX_NUM)
    {
        return "?";
    }

    return s_thr_name[idx];
}

const char *app_thr_unit(u8 idx)
{
    if (idx >= THR_IDX_NUM)
    {
        return "";
    }

    return s_thr_unit[idx];
}
