#include "port.h"
#include "mbport.h"
#include "mb.h"       
#include "mb_m.h"
#include "delay.h"

/* ==========================================================================
 * FreeModbus RTU 主机 —— 事件队列 + 请求等待（裸机）
 *
 * 原版用 RT-Thread 的 rt_mq（消息队列）和 rt_event（事件等待），裸机上：
 *   事件队列 -> 8 深环形缓冲（跨中断与主循环访问，进出都要临界区）
 *   请求等待 -> 轮询标志位 + eMBMasterPoll() 自驱动
 *
 * 为什么不能只用一个变量存事件：
 *   T3.5 超时事件与「收到一帧」事件可能在主循环还没来得及取时先后产生，
 *   单变量会把前一个冲掉，导致状态机漏处理。
 * ========================================================================== */

#define EVENT_QUEUE_SIZE    8

static eMBMasterEventType s_events[EVENT_QUEUE_SIZE];
static UCHAR              s_q_head  = 0;
static UCHAR              s_q_tail  = 0;
static UCHAR              s_q_count = 0;


volatile u8                  g_mb_req_done   = 0;
volatile eMBMasterReqErrCode g_mb_req_result = MB_MRE_NO_ERR;

BOOL xMBMasterPortEventInit(void)
{
    ENTER_CRITICAL_SECTION();
    s_q_head  = 0;
    s_q_tail  = 0;
    s_q_count = 0;
    EXIT_CRITICAL_SECTION();
    return TRUE;
}

BOOL xMBMasterPortEventPost(eMBMasterEventType eEvent)
{
    BOOL result = TRUE;

    ENTER_CRITICAL_SECTION();

    if (s_q_count >= EVENT_QUEUE_SIZE)
    {
        result = FALSE;         /* 队列满：丢弃新事件（正常运行跑不到这里） */
    }
    else
    {
        s_events[s_q_tail] = eEvent;
        s_q_tail = (UCHAR)((s_q_tail + 1) % EVENT_QUEUE_SIZE);
        s_q_count++;
    }

    EXIT_CRITICAL_SECTION();

    return result;
}

BOOL xMBMasterPortEventGet(eMBMasterEventType *eEvent)
{
    BOOL result = FALSE;

    ENTER_CRITICAL_SECTION();

    if (s_q_count > 0)
    {
        *eEvent = s_events[s_q_head];
        s_q_head = (UCHAR)((s_q_head + 1) % EVENT_QUEUE_SIZE);
        s_q_count--;
        result = TRUE;
    }

    EXIT_CRITICAL_SECTION();

    return result;
}


eMBMasterReqErrCode eMBMasterWaitRequestFinish(void)
{
    eMBMasterReqErrCode err = MB_MRE_NO_ERR;
    u32 wait = 0;

    g_mb_req_done = 0;

    while (g_mb_req_done == 0)
    {
        (void)eMBMasterPoll();      /* 驱动协议栈：收字节、T3.5 断帧、超时判定 */
        delay_us(50);
        wait++;

        if (wait > 20000)          /* 20000 * 50us = 1s 兜底 */
        {
            err = MB_MRE_TIMEDOUT;
            break;
        }
    }

    if (err == MB_MRE_NO_ERR)
    {
        err = g_mb_req_result;
    }

    return err;
}

/* ---- 裸机下没有 OS 资源，以下三个接口空实现 ---- */

void vMBMasterOsResInit(void)
{
}

BOOL xMBMasterRunResTake(int32_t time)
{
    (void)time;
    return TRUE;
}

void vMBMasterRunResRelease(void)
{
}
