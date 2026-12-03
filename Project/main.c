#include "stm32f10x.h"
#include "sys.h"
#include "delay.h"
#include "usart.h"
#include "led.h"
#include "exti.h"
#include "modbus.h"
#include "app_com_tim.h"
#include "App_FreeModbus_DataProcess.h"
#include "adc.h"
#include "dac.h"
#include "app_speed.h"
#include "app_ui.h"
#include "App_4g_DataProcess.h"
#include "app_threshold.h"
#include "app_alarm.h"
#include "app_cloud_cmd.h"

/* ==========================================================================
 * 定型机工况监测网关 - 主程序
 *
 * NVIC 优先级统一规划（NVIC_PriorityGroup_2：2 位抢占 0~3 + 2 位响应 0~3）
 *   TIM3   1ms 调度时基          抢占 0
 *   TIM2   FreeModbus T3.5 超时  抢占 1
 *   UART4  RS485 收发            抢占 1
 *   USART2 4G 模组 AT 通道       抢占 2
 *   EXTI0/1/4/9_5 四按键         抢占 3
 *   USART1 调试串口              抢占 3
 * ========================================================================== */

#define ALARM_REPEAT_MS     5000

/* 闪 n 下，用作启动进度指示 */
static void led_blink(u8 times)
{
    u8 i;

    for (i = 0; i < times; i++)
    {
        LED_ON();  delay_ms(120);
        LED_OFF(); delay_ms(180);
    }
}

/* 比对三台从机在线状态变化，打掉线/恢复日志，并对持续掉线做 5 秒限频提醒 */
static void check_slave_alarm(void)
{
    static u8  s_last_online[SLAVE_NUM] = {1, 1, 1};
    static u32 s_last_alarm_ms = 0;
    u8  i;
    u8  any_offline = 0;

    for (i = 0; i < SLAVE_NUM; i++)
    {
        if (s_last_online[i] != g_slave_online[i])
        {
            if (g_slave_online[i] != 0)
            {
                printf("[ALARM] 从机%u 已恢复在线\r\n", (unsigned int)(i + 1));
            }
            else
            {
                printf("[ALARM] 从机%u 掉线！连续 %u 次 200ms 无应答\r\n",
                       (unsigned int)(i + 1), (unsigned int)g_slave_fail_cnt[i]);
            }
            s_last_online[i] = g_slave_online[i];
        }

        if (g_slave_online[i] == 0)
        {
            any_offline = 1;
        }
    }

    if ((any_offline != 0) && ((g_sys_tick_ms - s_last_alarm_ms) >= ALARM_REPEAT_MS))
    {
        s_last_alarm_ms = g_sys_tick_ms;
        printf("[ALARM] 掉线持续中  在线状态=%u%u%u  超时累计=%u\r\n",
               (unsigned int)g_slave_online[0], (unsigned int)g_slave_online[1],
               (unsigned int)g_slave_online[2], (unsigned int)g_mb_timeout_cnt);
    }
}

/* 按键调 DAC 自测电压：PA0 加 100mV，PC4 减 100mV */
static void dac_key_adjust(u8 event)
{
    u16 mv = dac_get_mv();

    if (event == KEY_EVT_ADD)
    {
        if (mv <= (DAC_TEST_MV_MAX - DAC_TEST_MV_STEP)) { mv += DAC_TEST_MV_STEP; }
        else                                            { mv  = DAC_TEST_MV_MAX; }
        dac_set_mv(mv);
        printf("[DAC ] PA0 -> 自测电压 %umV\r\n", (unsigned int)mv);
    }
    else if (event == KEY_EVT_SUB)
    {
        if (mv >= DAC_TEST_MV_STEP) { mv -= DAC_TEST_MV_STEP; }
        else                        { mv  = 0; }
        dac_set_mv(mv);
        printf("[DAC ] PC4 -> 自测电压 %umV\r\n", (unsigned int)mv);
    }
    else
    {
       
    }
}

int main(void)
{
    u8  err;
    u8  last_err  = 0xFF;
    u16 last_speed = 0xFFFF;
    u8  page       = APP_UI_PAGE_MAIN;  /* 当前页面：主界面 / 阈值设置页 */
    u8  set_cursor = 0;                 /* 设置页光标，0~5 对应 6 个参数 */

    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
    delay_init();
    led_init();
    led_blink(1);                       /* 进度 1：已进 main */

    key_init();
    usart_init(115200);
    rs485_init();

    printf("\r\n==============================================\r\n");
    printf("[BOOT] 定型机工况监测网关 Day3-3.2 LCD主界面\r\n");
    printf("[BOOT] SYSCLK = %u Hz\r\n", (unsigned int)SystemCoreClock);
    printf("[BOOT] UART4  = 9600-8-E-1 (PC10/PC11) RS485, 方向 PC8\r\n");
    printf("[BOOT] 从机   = 1:E5CC / 2:压力 / 3:能耗\r\n");
    printf("[BOOT] 车速   = PC3/ADC1_IN13, 10点均值, 0~4095 -> 0~200m/min\r\n");
    printf("[BOOT] LCD    = ST7735 160x128 软件SPI PB5~PB9\r\n");
    printf("[BOOT] 自测   = DAC1(PA4) 短接 PC3, PA0加/PC4减 100mV\r\n");
    printf("==============================================\r\n");

    adc_speed_init();
    app_speed_init();
    dac_test_init();

    app_com_tim_init();
    led_blink(2);                       /* 进度 2：TIM3 已启动 */
    printf("[TASK] TIM3 1ms 时基已启动（500ms 轮询 / 10ms ADC 采样）\r\n");

    printf("[TASK] 初始化阈值表 ...\r\n");
    app_thr_init();
    app_alarm_init();
    app_cmd_init();                     /* cJSON 挂静态池分配器 */
    printf("[TASK] 阈值已装载: TEMP 80.0C / SPEED 150.0 / PRESS 1.20MPa\r\n");
    printf("[TASK]              POWER 30.0kW / STEAM 8.0 / ENERGY 300.0kWh\r\n");

    printf("[TASK] 初始化 LCD ...\r\n");
    app_ui_init();                      /* 先点亮屏幕，界面优先于协议栈 */
    printf("[TASK] LCD 初始化完成，主界面已绘制\r\n");

    printf("[TASK] 初始化 Modbus 主机栈 ...\r\n");
    app_modbus_init();
    printf("[TASK] Modbus 主机栈就绪\r\n");

    led_blink(3);                       /* 进度 3：协议栈 + 界面就绪 */
    printf("[TASK] 开始三从机轮询 + 车速采集 + LCD 刷新...\r\n");

    printf("[TASK] 初始化 4G 模组 ...\r\n");
    app_4g_init();
    printf("[TASK] 4G 模组自检结束\r\n");

    while (1)
    {
        u8 key_event = key_get_event();

        /* 同一个按键在两页含义不同：先分页面，再分键 */
        if (key_event != KEY_EVT_NONE)
        {
            if (page == APP_UI_PAGE_MAIN)
            {
                switch (key_event)
                {
                    case KEY_EVT_ADD:
                    case KEY_EVT_SUB:
                        dac_key_adjust(key_event);      /* 主界面：调 DAC 自测电压 */
                        break;

                    case KEY_EVT_OK:                    /* PC5：进阈值设置页 */
                        page       = APP_UI_PAGE_SETTING;
                        set_cursor = THR_IDX_TEMP;
                        app_ui_show_setting(set_cursor);
                        printf("[KEY] PC5 -> 进入阈值设置页\r\n");
                        break;

                    case KEY_EVT_BACK:
                        printf("[KEY] PC1 -> 已在主界面，无需返回\r\n");
                        break;

                    default:
                        break;
                }
            }
            else
            {
                switch (key_event)
                {
                    case KEY_EVT_ADD:
                        app_thr_step_up(set_cursor);
                        app_ui_show_setting(set_cursor);
                        printf("[THR ] %s 上限 -> %d  步进 %d (%s)\r\n",
                               app_thr_name(set_cursor), (int)app_thr_get(set_cursor),
                               (int)app_thr_step(set_cursor), app_thr_unit(set_cursor));
                        break;

                    case KEY_EVT_SUB:
                        app_thr_step_down(set_cursor);
                        app_ui_show_setting(set_cursor);
                        printf("[THR ] %s 上限 -> %d  步进 %d (%s)\r\n",
                               app_thr_name(set_cursor), (int)app_thr_get(set_cursor),
                               (int)app_thr_step(set_cursor), app_thr_unit(set_cursor));
                        break;

                    case KEY_EVT_OK:                    /* PC5：光标下移，到尾循环回第一项 */
                        set_cursor = (u8)((set_cursor + 1) % THR_IDX_NUM);
                        app_ui_show_setting(set_cursor);
                        printf("[KEY] 光标 -> %s\r\n", app_thr_name(set_cursor));
                        break;

                    case KEY_EVT_BACK:                  /* PC1：回主界面 */
                        page = APP_UI_PAGE_MAIN;
                        app_ui_show_main();
                        app_ui_refresh();               /* 立刻补一次数值，不留空屏 */
                        printf("[KEY] PC1 -> 返回主界面\r\n");
                        break;

                    default:
                        break;
                }
            }
        }

        /* 报警时 PA6 每 300ms 翻转一次 = 约 1.7Hz 快闪；
         * 无报警时这个标志照常到点，只是清掉不动作。 */
        if (flag_alarm_led)
        {
            flag_alarm_led = 0;

            if (app_alarm_any() != 0)
            {
                LED_TOGGLE();
            }
        }

        app_modbus_poll();              /* 无条件推进协议栈 */
        app_4g_poll();
        app_cmd_poll();                 /* 下发队列：每轮最多写一个寄存器 */

        /* ---------------- 10s：云端 6 参数上报 ----------------
         * 这里只置请求标志，真正的组包与发送在 app_4g_poll 里做，
         * 保证主循环不会因为等模组应答而卡住。 */
        if (flag_cloud_report)
        {
            flag_cloud_report = 0;
            app_4g_report();
        }

        /* ---------------- 5min：校时（天气在下一轮实现） ----------------
         * 同样只置请求标志，真正的 AT+CCLK? 在 app_4g_poll 里发。 */
        if (flag_weather)
        {
            flag_weather = 0;
            app_4g_time_request();
            app_4g_weather_request();
        }

        /* ---------------- 10ms：采一次车速 ---------------- */
        if (flag_speed_sample)
        {
            flag_speed_sample = 0;
            app_speed_sample();
        }

        /* ---------------- 500ms：轮询 + 刷屏 ---------------- */
        if (flag_modbus_poll)
        {
            flag_modbus_poll = 0;

            err = app_modbus_poll_slaves();
            check_slave_alarm();

            /* 轮询结果出来后重算报警位：超限 / 所属从机掉线 / E5CC 硬件报警 */
            app_alarm_update();

            /* LED 节奏：正常时这里 500ms 翻转一次 = 1Hz 慢闪；
             * 有报警时不在这里动，交给 300ms 的 flag_alarm_led 快闪 */
            if (app_alarm_any() == 0)
            {
                LED_TOGGLE();
            }

            /* 只有主界面才刷数值：在设置页上刷会把阈值覆盖成实时值 */
            if (page == APP_UI_PAGE_MAIN)
            {
                app_ui_refresh();       /* 6 参数刷新，只重画数值区 */
            }

            if (err == 0)
            {
                switch (g_last_polled_idx)
                {
                    case 0:
                        printf("[1 E5CC  ] PV=");
                        app_modbus_print_x10(app_modbus_get_pv());
                        printf("C  SV=");
                        app_modbus_print_x10(app_modbus_get_sv());
                        printf("C  ALM=%u\r\n", (unsigned int)app_modbus_get_alm());
                        break;

                    case 1:
                        printf("[2 PRESS ] P=");
                        app_modbus_print_x100(app_modbus_get_press());
                        printf("MPa\r\n");
                        break;

                    default:
                        printf("[3 ENERGY] W=%u  S=%u  E=%u\r\n",
                               (unsigned int)app_modbus_get_power(),
                               (unsigned int)app_modbus_get_steam(),
                               (unsigned int)app_modbus_get_energy());
                        break;
                }
            }
            else if (err != last_err)
            {
                printf("[POLL] 从机%u 无应答 err=%u  在线=%u%u%u  tmo=%u rx=%u exe=%u\r\n",
                       (unsigned int)(g_last_polled_idx + 1), (unsigned int)err,
                       (unsigned int)g_slave_online[0], (unsigned int)g_slave_online[1],
                       (unsigned int)g_slave_online[2], (unsigned int)g_mb_timeout_cnt,
                       (unsigned int)g_mb_recv_err_cnt, (unsigned int)g_mb_exec_err_cnt);
            }

            last_err = err;

            /* 车速变化超过 0.5 才打印，便于和屏幕上数字对照 */
            if ((app_speed_get_x10() > (last_speed + 5)) ||
                (app_speed_get_x10() + 5 < last_speed) ||
                (last_speed == 0xFFFF))
            {
                last_speed = app_speed_get_x10();
                printf("[SPEED] ADC均值=%u  车速=", (unsigned int)app_speed_get_raw_avg());
                app_speed_print();
                printf(" m/min  (DAC设定=%umV)\r\n", (unsigned int)dac_get_mv());
            }
        }
    }
}
