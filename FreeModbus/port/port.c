#include "port.h"

/* ==========================================================================
 * 临界区实现（裸机）
 *   为什么不直接用 __disable_irq()/__enable_irq()：
 *   协议栈里临界区可能嵌套调用，直接开中断会把外层临界区也提前打开，
 *   导致共享状态被中断打断。这里用嵌套计数，退出到最外层才真正开中断。
 * ========================================================================== */

static UCHAR ucCriticalNesting = 0;

void vMBPortEnterCritical(void)
{
    __disable_irq();
    ucCriticalNesting++;
}

void vMBPortExitCritical(void)
{
    if (ucCriticalNesting > 0)
    {
        ucCriticalNesting--;

        if (ucCriticalNesting == 0)
        {
            __enable_irq();
        }
    }
}
