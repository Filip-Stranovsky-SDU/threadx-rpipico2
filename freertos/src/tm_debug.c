#if TM_DEBUG
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/watchdog.h"
#include "FreeRTOS.h"
#include "task.h"
#include "tm_debug.h"

#define MAGIC_RUN   0xDB600000u
#define MAGIC_FAULT 0xDBFA0000u
#define MAGIC_TICKS 0xDB0C0000u

volatile uint32_t tm_debug_entries;
#ifndef TM_DEBUG_REBOOT_SECONDS
#define TM_DEBUG_REBOOT_SECONDS 5
#endif

void tm_debug_report(void)
{
    uint32_t *s = (uint32_t *) watchdog_hw->scratch;
    if ((s[0] & 0xFFFF0000u) == MAGIC_RUN)
        printf("DEBUG previous boot hung (watchdog): stage=%lx\n", (unsigned long) s[1]);
    else if ((s[0] & 0xFFFF0000u) == MAGIC_FAULT)
        printf("DEBUG previous boot HARDFAULT: pc=%08lx lr=%08lx hfsr_hi=%04lx stage=%lx\n",
               (unsigned long) s[2], (unsigned long) s[3], (unsigned long) s[0] & 0xFFFF, (unsigned long) s[1]);
    else if ((s[0] & 0xFFFF0000u) == MAGIC_TICKS)
        printf("DEBUG previous boot ran: ticks=%lu task_entries=%lu stage=%lx\n",
               (unsigned long) s[2], (unsigned long) s[3], (unsigned long) s[1]);
    else
        printf("DEBUG no previous record\n");
    s[0] = 0;
}

void tm_debug_arm(void)
{
    watchdog_hw->scratch[0] = MAGIC_RUN;
    watchdog_enable(3000, true);
}

/* Tick hook: feed the watchdog; after 5 s record that the scheduler ran and reboot. */
void vApplicationTickHook(void)
{
    watchdog_update();
    if (xTaskGetTickCountFromISR() == TM_DEBUG_REBOOT_SECONDS * configTICK_RATE_HZ)
    {
        watchdog_hw->scratch[2] = xTaskGetTickCountFromISR();
        watchdog_hw->scratch[3] = tm_debug_entries;
        watchdog_hw->scratch[0] = MAGIC_TICKS;
        watchdog_reboot(0, 0, 0);
        for (;;) { }
    }
}

#if defined(__arm__)
void tm_debug_fault_c(uint32_t *frame)
{
    volatile uint32_t cfsr = *(volatile uint32_t *) 0xE000ED28u;
    volatile uint32_t hfsr = *(volatile uint32_t *) 0xE000ED2Cu;
    (void) cfsr;
    watchdog_hw->scratch[2] = frame[6];   /* stacked PC */
    watchdog_hw->scratch[3] = frame[5];   /* stacked LR */
    watchdog_hw->scratch[0] = MAGIC_FAULT | ((hfsr >> 16) & 0xFFFFu);
    watchdog_reboot(0, 0, 0);
    for (;;) { }
}

__attribute__((naked)) void isr_hardfault(void)
{
    __asm volatile(
        "tst lr, #4\n"
        "ite eq\n"
        "mrseq r0, msp\n"
        "mrsne r0, psp\n"
        "b tm_debug_fault_c\n");
}
#endif /* __arm__ */
#endif
