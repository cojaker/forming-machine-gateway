#include "app_alarm.h"
#include "app_threshold.h"
#include "app_speed.h"
#include "App_FreeModbus_DataProcess.h"

#define ALM_NO_SLAVE    0xFF       /* 该参数不来自任何从机 */

static u8 s_alm_item[THR_IDX_NUM];  /* 每个参数一个报警位 */
static u8 s_alm_any = 0;            /* 汇总位，避免界面每行都去遍历数组 */

/* 取某个参数的实时值，定点单位与阈值表一致 */
static s16 alarm_value_of(u8 idx)
{
    switch (idx)
    {
        case THR_IDX_TEMP:   return app_modbus_get_pv();          /* x10   */
        case THR_IDX_SPEED:  return (s16)app_speed_get_x10();     /* x10   */
        case THR_IDX_PRESS:  return app_modbus_get_press();       /* x100  */
        case THR_IDX_POWER:  return (s16)app_modbus_get_power();  /* x10   */
        case THR_IDX_STEAM:  return (s16)app_modbus_get_steam();  /* x10   */
        case THR_IDX_ENERGY: return (s16)app_modbus_get_energy(); /* x10   */
        default:             return 0;
    }
}

/* 某个参数来自哪台从机（0/1/2）；车速是本地 ADC，返回 ALM_NO_SLAVE */
static u8 alarm_slave_of(u8 idx)
{
    switch (idx)
    {
        case THR_IDX_TEMP:   return 0U;             /* 从机 1：E5CC    */
        case THR_IDX_PRESS:  return 1U;             /* 从机 2：压力    */
        case THR_IDX_POWER:
        case THR_IDX_STEAM:
        case THR_IDX_ENERGY: return 2U;             /* 从机 3：能耗    */
        default:             return ALM_NO_SLAVE;   /* 车速：本地采集  */
    }
}

void app_alarm_init(void)
{
    u8 i;

    for (i = 0; i < THR_IDX_NUM; i++)
    {
        s_alm_item[i] = 0;
    }

    s_alm_any = 0;
}

void app_alarm_update(void)
{
    u8 i;

    s_alm_any = 0;

    for (i = 0; i < THR_IDX_NUM; i++)
    {
        u8 bad = 0;
        u8 slave;

        /* 触发源 1：实时值超过阈值上限。
         * 只比大小不看符号：温度可能为负，负值不会大于正阈值，天然不报警。 */
        if (alarm_value_of(i) > app_thr_get(i))
        {
            bad = 1;
        }

        /* 触发源 2：所属从机掉线。掉线时读数停在最后一次成功的值，
         * 已经不可信，所以整项标红——这比只打一行日志更容易被现场发现。 */
        slave = alarm_slave_of(i);
        if ((slave != ALM_NO_SLAVE) && (g_slave_online[slave] == 0))
        {
            bad = 1;
        }

        s_alm_item[i] = bad;

        if (bad != 0)
        {
            s_alm_any = 1;
        }
    }
}

u8 app_alarm_get(u8 idx)
{
    if (idx >= THR_IDX_NUM)
    {
        return 0;
    }

    return s_alm_item[idx];
}

u8 app_alarm_any(void)
{
    /* E5CC 硬件报警也算"系统有报警"：否则状态条已经变红，
     * 灯却还按 1Hz 慢闪，两者不同步，现场会以为是两个问题。 */
    if (s_alm_any != 0)
    {
        return 1;
    }

    return app_alarm_e5();
}

u8 app_alarm_e5(void)
{
    /* E5CC 的报警状态字：0 表示无报警，非 0 就点亮状态条的 E5! */
    return (app_modbus_get_alm() != 0U) ? 1U : 0U;
}

u8 app_alarm_count(void)
{
    u8 i;
    u8 n = 0;

    for (i = 0; i < THR_IDX_NUM; i++)
    {
        if (s_alm_item[i] != 0)
        {
            n++;
        }
    }

    return n;
}
