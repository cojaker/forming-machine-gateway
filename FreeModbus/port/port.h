#ifndef _PORT_H
#define _PORT_H


#include "sys.h"
#include "mbconfig.h"

#include <assert.h>
#include <stdint.h>
#include <stddef.h>         /* NULL */

#define INLINE
#define PR_BEGIN_EXTERN_C           extern "C" {
#define PR_END_EXTERN_C             }

/* 临界区：进入时关中断，退出时按嵌套层数恢复 */
#define ENTER_CRITICAL_SECTION( )   vMBPortEnterCritical( )
#define EXIT_CRITICAL_SECTION( )    vMBPortExitCritical( )

typedef uint8_t     BOOL;

typedef unsigned char UCHAR;
typedef char          CHAR;

typedef uint16_t    USHORT;
typedef int16_t     SHORT;

typedef uint32_t    ULONG;
typedef int32_t     LONG;

void vMBPortEnterCritical( void );
void vMBPortExitCritical( void );

#endif
