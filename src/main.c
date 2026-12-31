/* Thread-Metric FreeRTOS runner: one test per boot, watchdog reboot between tests. */
#include <stdint.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/irq.h"
#include "hardware/watchdog.h"
#include "FreeRTOS.h"
#include "task.h"
#include "tm_api.h"
#include "tm_debug.h"

#ifndef TM_CYCLES
#define TM_CYCLES 1     /* reporting periods per test */
#endif
#ifndef FREERTOS_KERNEL_COMMIT
#define FREERTOS_KERNEL_COMMIT "unknown"
#endif

_Static_assert(configTICK_RATE_HZ == 100, "tick rate must match the ThreadX build");

/* Read by TM_CAUSE_INTERRUPT in tm_porting_layer.h. */
volatile uint32_t tm_software_irq_number;
volatile uint32_t tm_software_irq_meifa_value;
extern volatile BaseType_t tm_isr_yield_required;

void tm_basic_processing_main(void);
void tm_cooperative_scheduling_main(void);
void tm_preemptive_scheduling_main(void);
void tm_interrupt_processing_main(void);
void tm_interrupt_preemption_processing_main(void);
void tm_message_processing_main(void);
void tm_synchronization_processing_main(void);
void tm_memory_allocation_main(void);
void tm_interrupt_handler(void);
void tm_interrupt_preemption_handler(void);

static void interrupt_isr(void)
{
    tm_isr_yield_required = pdFALSE;
    tm_interrupt_handler();
    portYIELD_FROM_ISR(tm_isr_yield_required);
}

static void interrupt_preemption_isr(void)
{
    tm_isr_yield_required = pdFALSE;
    tm_interrupt_preemption_handler();
    portYIELD_FROM_ISR(tm_isr_yield_required);
}

typedef struct {
    const char *name;
    void (*start)(void);
    irq_handler_t isr;          /* NULL if the test raises no interrupt */
} tm_test_t;

static const tm_test_t tests[] = {
    { "basic processing",        tm_basic_processing_main,           NULL },
    { "cooperative scheduling",  tm_cooperative_scheduling_main,     NULL },
    { "preemptive scheduling",   tm_preemptive_scheduling_main,      NULL },
    { "interrupt processing",    tm_interrupt_processing_main,       interrupt_isr },
    { "interrupt preemption",    tm_interrupt_preemption_processing_main, interrupt_preemption_isr },
    { "message processing",      tm_message_processing_main,         NULL },
    { "synchronization",         tm_synchronization_processing_main, NULL },
    { "memory allocation",       tm_memory_allocation_main,          NULL },
};
#define TEST_COUNT (sizeof tests / sizeof tests[0])

/* Watchdog scratch 0..3 survive a watchdog reboot and are zero after power-on. */
#define STATE_MAGIC 0x544D0000u

static uint32_t test_index;
static StaticTask_t supervisor_tcb;
static StackType_t supervisor_stack[512];

/* One below the timer task, like ThreadX priority 1: ends the test. */
static void supervisor_task(void *arg)
{
    (void)arg;
    
for (unsigned s = 1; s <= TM_CYCLES * TM_TEST_DURATION + 1; s++) {
    vTaskDelay(configTICK_RATE_HZ);
    TM_DEBUG_STAGE(0x500 + s);
    printf("alive %u\n", s);
    stdio_flush();
    TM_DEBUG_STAGE(0x600 + s);
}
    watchdog_hw->scratch[0] = STATE_MAGIC | (test_index + 1);
    stdio_flush();
    watchdog_reboot(0, 0, 0);
    for (;;) tight_loop_contents();
}

static void setup_software_irq(irq_handler_t isr)
{
    uint32_t irq = (uint32_t) user_irq_claim_unused(true);

    tm_software_irq_number = irq;
    /* Hazard3 MEIFA: window index in bits 4:0, bit within window in 31:16. */
    tm_software_irq_meifa_value = (irq / 16u) | ((1u << (irq % 16u)) << 16);

    irq_set_exclusive_handler(irq, isr);
    irq_set_enabled(irq, true);
}

int main(void)
{
    stdio_init_all();
    sleep_ms(500);

    uint32_t state = watchdog_hw->scratch[0];
    test_index = ((state & 0xFFFF0000u) == STATE_MAGIC) ? (state & 0xFFFFu) : 0;

    if (test_index >= TEST_COUNT) {
        watchdog_hw->scratch[0] = 0;    /* next manual reset starts over */
        printf("=== all Thread-Metric tests done ===\n");
        for (;;) __asm volatile ("wfi");
    }

    tm_debug_report();

#if defined(__riscv)
    const char *arch = "Hazard3 (RISC-V)";
#else
    const char *arch = "Cortex-M33";
#endif
    const tm_test_t *t = &tests[test_index];
    if (test_index == 0) {
        printf("clk_sys=%lu ticks_per_second=%u duration=%u\n",
            (unsigned long)clock_get_hz(clk_sys),
            (unsigned)configTICK_RATE_HZ, (unsigned)TM_TEST_DURATION);
        printf("FreeRTOS %s commit: %s\nCompiler: %s\nCore: %s Optimization: %s\n",
            tskKERNEL_VERSION_NUMBER, FREERTOS_KERNEL_COMMIT, __VERSION__, arch,
            TM_OPT_LEVEL_STRING);
    }

    printf("\n=== [%lu/%u] %s ===\n", (unsigned long)(test_index + 1),
           (unsigned)TEST_COUNT, t->name);

    stdio_flush();

    if (t->isr) {
        setup_software_irq(t->isr);
    }

    TM_DEBUG_STAGE(1);
    t->start();     /* creates the test's tasks and objects */

    xTaskCreateStatic(supervisor_task, "supervisor",
                      sizeof supervisor_stack / sizeof supervisor_stack[0], NULL,
                      configMAX_PRIORITIES - 2, supervisor_stack, &supervisor_tcb);

    TM_DEBUG_STAGE(2);
    tm_debug_arm();
        puts("XD: starting scheduler");

    vTaskStartScheduler();

    TM_DEBUG_STAGE(0xEE);
    for (;;) { }
}
