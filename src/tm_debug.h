#ifndef TM_DEBUG_H
#define TM_DEBUG_H
/* Debug-only instrumentation (build with -DTM_DEBUG=1). Records progress and fault
   information in the watchdog scratch registers, which survive a watchdog reset,
   and reboots so that the board never needs a manual BOOTSEL replug. */
#if TM_DEBUG
#include "hardware/structs/watchdog.h"
#define TM_DEBUG_STAGE(n) (watchdog_hw->scratch[1] = (n))
void tm_debug_report(void);
void tm_debug_arm(void);
#else
#define TM_DEBUG_STAGE(n) ((void) 0)
static inline void tm_debug_report(void) {}
static inline void tm_debug_arm(void) {}
#endif
#endif
