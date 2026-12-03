#include "App_FreeModbus_DataProcess.h"
#include "usart.h"
#include "mb.h"
#include "mb_m.h"
#include "mbport.h"
#include "mbconfig.h"


u16 g_slave_regs[SLAVE_NUM][4];

/* 从机在线状态：上电假定全部在线，连续失败达阈值才判掉线 */
u8 g_slave_online[SLAVE_NUM]   = {1, 1, 1};
u8 g_slave_fail_cnt[SLAVE_NUM] = {0, 0, 0};

/* 上一轮实际轮询的从机下标（主循环打印用） */
u8 g_last_polled_idx = 0;

/* 轮询状态机当前步：0=下一次读从站1，1=从站2，2=从站3 */
static u8 s_next_slave = 0;

/* 协议栈请求结果标志（定义在 FreeModbus\port\portevent_m.c） */
extern volatile u8                  g_mb_req_done;
extern volatile eMBMasterReqErrCode g_mb_req_result;

volatile u16 g_mb_ok_cnt       = 0;
volatile u16 g_mb_timeout_cnt  = 0;
volatile u16 g_mb_recv_err_cnt = 0;
volatile u16 g_mb_exec_err_cnt = 0;


void app_modbus_init(void)
{
    eMBErrorCode status;
    u8 i, j;

    /* 缓存清零：不清的话，从机没应答时主循环打印的是上电随机值 */
    for (i = 0; i < SLAVE_NUM; i++)
    {
        for (j = 0; j < 4; j++)
        {
            g_slave_regs[i][j] = 0;
        }
        g_slave_fail_cnt[i] = 0;
        g_slave_online[i]   = 1;
    }

    s_next_slave = 0;

    /* 参数：RTU 模式、端口号 1、9600、偶校验 */
    status = eMBMasterInit(MB_RTU, 1, 9600, MB_PAR_EVEN);
    if (status != MB_ENOERR)
    {
        printf("[MB] 主机初始化失败, err=%d\r\n", (int)status);
        return;
    }

    status = eMBMasterEnable();
    if (status != MB_ENOERR)
    {
        printf("[MB] 主机使能失败, err=%d\r\n", (int)status);
        return;
    }

    printf("[MB] FreeModbus 主机就绪: RTU 9600-8-E-1, 从机数=%d, 响应超时=%dms\r\n",
           (int)MB_MASTER_TOTAL_SLAVE_NUM, (int)MB_MASTER_TIMEOUT_MS_RESPOND);
}
/* 主循环每轮调用：非阻塞，处理事件队列里的收发与超时 */
void app_modbus_poll(void)
{
    (void)eMBMasterPoll();
}


u8 app_modbus_poll_slaves(void)
{
    eMBMasterReqErrCode err;
    u8 slave;
    u8 reg_num;
    u8 step;

    /* 取本轮要读的从机，并把状态机推进到下一台 */
    step         = s_next_slave;
    s_next_slave = (u8)((s_next_slave + 1) % SLAVE_NUM);
    g_last_polled_idx = step;

    switch (step)
    {
        case 0:     /* 从站1：E5CC 温控表，连读 4 个 */
            slave   = SLAVE_ADDR_E5CC;
            reg_num = E5CC_REG_NUM;
            break;

        case 1:     /* 从站2：压力变送器，1 个 */
            slave   = SLAVE_ADDR_PRESS;
            reg_num = PRESS_REG_NUM;
            break;

        default:    /* 从站3：能耗仪表，3 个 */
            slave   = SLAVE_ADDR_ENERGY;
            reg_num = ENERGY_REG_NUM;
            break;
    }

    /* 起始偏移一律 0（各从机的 40001），超时 200ms */
    err = eMBMasterReqReadHoldingRegister(slave, 0, reg_num, 200);

    /* ---- 更新该从机的在线状态 ---- */
    if (err == MB_MRE_NO_ERR)
    {
        g_slave_fail_cnt[slave - 1] = 0;
        g_slave_online[slave - 1]   = 1;
    }
    else
    {
        if (g_slave_fail_cnt[slave - 1] < 255)
        {
            g_slave_fail_cnt[slave - 1]++;
        }

        if (g_slave_fail_cnt[slave - 1] >= SLAVE_OFFLINE_TH)
        {
            g_slave_online[slave - 1] = 0;
        }
    }

    return ((err == MB_MRE_NO_ERR) ? 0 : (u8)err);
}

/* 单读从站1：单机联调时用，保留便于回归测试 */
u8 app_modbus_read_e5cc(void)
{
    eMBMasterReqErrCode err;

    err = eMBMasterReqReadHoldingRegister(SLAVE_ADDR_E5CC, 0, E5CC_REG_NUM, 200);

    if (err == MB_MRE_NO_ERR)
    {
        g_slave_fail_cnt[SLAVE_ADDR_E5CC - 1] = 0;
        g_slave_online[SLAVE_ADDR_E5CC - 1]   = 1;
    }

    return (u8)err;
}

/* 从机地址表：下标 0~2 对应 E5CC / 压力 / 能耗，与界面 6 行、阈值表顺序一致 */
static const u8 s_slave_addr[SLAVE_NUM] =
{
    SLAVE_ADDR_E5CC, SLAVE_ADDR_PRESS, SLAVE_ADDR_ENERGY
};

/* 写一个保持寄存器（40001 起）。
 *   slave_idx：0~2 的从机下标
 *   reg_idx  ：0~3 的寄存器偏移
 * 返回值：0 = 成功，非 0 = FreeModbus 错误码。
 * 注意这是同步调用，内部会等从机应答，最坏阻塞 MB_MASTER_TIMEOUT_MS_RESPOND（200ms）。
 * 所以调用方必须一次只写一项，不能 5 项连着写。 */
u8 app_modbus_write_reg(u8 slave_idx, u8 reg_idx, u16 value)
{
    eMBMasterReqErrCode err;

    if (slave_idx >= SLAVE_NUM)
    {
        return 0xFF;
    }

    if (reg_idx > 3)
    {
        return 0xFE;
    }

    err = eMBMasterReqWriteHoldingRegister(s_slave_addr[slave_idx],
                                           (USHORT)reg_idx,
                                           (USHORT)value,
                                           200);

    return (err == MB_MRE_NO_ERR) ? 0 : (u8)err;
}

/* ---------- 取值：0.1 / 0.01 单位的有符号整数 ----------
 * 用 s16 而不是 u16：E5CC 在低温工况下会返回负值，
 * 按 u16 解释 0xFFFF 会变成 65535，打印出来是 6553.5℃ 这种荒唐数。 */
s16 app_modbus_get_pv(void)
{
    return (s16)g_slave_regs[SLAVE_ADDR_E5CC - 1][E5CC_REG_PV];
}

s16 app_modbus_get_sv(void)
{
    return (s16)g_slave_regs[SLAVE_ADDR_E5CC - 1][E5CC_REG_SV];
}

u16 app_modbus_get_alm(void)
{
    return g_slave_regs[SLAVE_ADDR_E5CC - 1][E5CC_REG_ALM];
}

s16 app_modbus_get_press(void)
{
    return (s16)g_slave_regs[SLAVE_ADDR_PRESS - 1][PRESS_REG_P];
}

u16 app_modbus_get_power(void)
{
    return g_slave_regs[SLAVE_ADDR_ENERGY - 1][ENERGY_REG_POWER];
}

u16 app_modbus_get_steam(void)
{
    return g_slave_regs[SLAVE_ADDR_ENERGY - 1][ENERGY_REG_STEAM];
}

u16 app_modbus_get_energy(void)
{
    return g_slave_regs[SLAVE_ADDR_ENERGY - 1][ENERGY_REG_TOTAL];
}

/* 打印一位小数。不用浮点：printf 的 %f 会拉进约 2KB 的浮点库。 */
void app_modbus_print_x10(s16 value)
{
    int iv = (int)value;

    if (iv < 0)
    {
        printf("-%d.%d", (0 - iv) / 10, (0 - iv) % 10);
    }
    else
    {
        printf("%d.%d", iv / 10, iv % 10);
    }
}

/* 打印两位小数（压力用 0.01MPa 单位） */
void app_modbus_print_x100(s16 value)
{
    int iv = (int)value;

    if (iv < 0)
    {
        printf("-%d.%02d", (0 - iv) / 100, (0 - iv) % 100);
    }
    else
    {
        printf("%d.%02d", iv / 100, iv % 100);
    }
}

/* ==========================================================================
 * 一、寄存器回调（协议栈 -> 应用）
 * 签名必须与 mb_m.h 完全一致：
 *   保持寄存器 / 线圈     ：4 个参数（最后一个 eMBRegisterMode，因为可读可写）
 *   输入寄存器 / 离散输入 ：3 个参数（只读量，协议栈不传 eMode）
 * ========================================================================== */

/* 保持寄存器（功能码 03/06/16）：把应答写进本地缓存
 * 协议栈传进来的 usAddress 已经 +1，减 1 才是 0 基偏移 */
eMBErrorCode eMBMasterRegHoldingCB(UCHAR *pucRegBuffer, USHORT usAddress,
                                   USHORT usNRegs, eMBRegisterMode eMode)
{
    UCHAR  slave;
    USHORT offset;
    USHORT i;

    (void)eMode;        /* 主机侧无论 READ 还是 WRITE，语义都是「把应答写进缓存」 */

    slave = ucMBMasterGetDestAddress();

    if ((slave < 1) || (slave > SLAVE_NUM))
    {
        return MB_ENOREG;
    }

    if (usAddress == 0)
    {
        return MB_ENOREG;       /* 防止减 1 后变成 65535 越界写 */
    }

    offset = (USHORT)(usAddress - 1);

    if ((offset + usNRegs) > 4)
    {
        return MB_ENOREG;
    }

    for (i = 0; i < usNRegs; i++)
    {
        g_slave_regs[slave - 1][offset + i] =
            (u16)((((u16)pucRegBuffer[0]) << 8) | ((u16)pucRegBuffer[1]));
        pucRegBuffer += 2;
    }

    return MB_ENOERR;
}

/* 输入寄存器（功能码 04）：只读，3 个参数。本工程三台从机都用 03，不需要 */
eMBErrorCode eMBMasterRegInputCB(UCHAR *pucRegBuffer, USHORT usAddress, USHORT usNRegs)
{
    (void)pucRegBuffer;
    (void)usAddress;
    (void)usNRegs;
    return MB_ENOREG;
}

/* 线圈（功能码 01/05/15）：本工程不使用 */
eMBErrorCode eMBMasterRegCoilsCB(UCHAR *pucRegBuffer, USHORT usAddress,
                                 USHORT usNCoils, eMBRegisterMode eMode)
{
    (void)pucRegBuffer;
    (void)usAddress;
    (void)usNCoils;
    (void)eMode;
    return MB_ENOREG;
}

/* 离散输入（功能码 02）：只读，3 个参数。本工程不使用 */
eMBErrorCode eMBMasterRegDiscreteCB(UCHAR *pucRegBuffer, USHORT usAddress, USHORT usNDiscrete)
{
    (void)pucRegBuffer;
    (void)usAddress;
    (void)usNDiscrete;
    return MB_ENOREG;
}

/* 功能码 17（报告从机 ID）：mb_m.c 的功能码表里无条件引用了它，
 * 但主机永远不会收到该请求，这里只做占位以通过链接。 */
eMBException eMBFuncReportSlaveID(UCHAR *pucFrame, USHORT *usLen)
{
    (void)pucFrame;
    (void)usLen;
    return MB_EX_ILLEGAL_FUNCTION;
}

/* ==========================================================================
 * 二、请求结果回调（协议栈 -> 应用）
 * 这里只置标志与计数，绝不做打印：这几个函数在协议栈处理流程里被调用，
 * 打印会拖慢轮询节奏，日志统一放到主循环。
 * ========================================================================== */

void vMBMasterCBRequestScuuess(void)
{
    g_mb_ok_cnt++;
    g_mb_req_result = MB_MRE_NO_ERR;
    g_mb_req_done   = 1;
}

void vMBMasterErrorCBRespondTimeout(UCHAR ucDestAddress, const UCHAR *pucPDUData,
                                    USHORT usPDULength)
{
    (void)ucDestAddress;
    (void)pucPDUData;
    (void)usPDULength;

    g_mb_timeout_cnt++;
    g_mb_req_result = MB_MRE_TIMEDOUT;
    g_mb_req_done   = 1;
}

void vMBMasterErrorCBReceiveData(UCHAR ucDestAddress, const UCHAR *pucPDUData,
                                 USHORT usPDULength)
{
    (void)ucDestAddress;
    (void)pucPDUData;
    (void)usPDULength;

    g_mb_recv_err_cnt++;
    g_mb_req_result = MB_MRE_REV_DATA;
    g_mb_req_done   = 1;
}

void vMBMasterErrorCBExecuteFunction(UCHAR ucDestAddress, const UCHAR *pucPDUData,
                                     USHORT usPDULength)
{
    (void)ucDestAddress;
    (void)pucPDUData;
    (void)usPDULength;

    g_mb_exec_err_cnt++;
    g_mb_req_result = MB_MRE_EXE_FUN;
    g_mb_req_done   = 1;
}
