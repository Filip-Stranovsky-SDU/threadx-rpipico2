/* Thread-Metric ThreadX runner: one test per boot, watchdog reboot between tests. */
#include <stdint.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/irq.h"
#include "hardware/watchdog.h"
#include "tx_api.h"
#include "tm_api.h"

#ifndef TM_CYCLES
#define TM_CYCLES 1     /* reporting periods per test */
#endif
#ifndef THREADX_COMMIT
#define THREADX_COMMIT "unknown"
#endif
#ifndef TM_OPT_LEVEL_STRING
#define TM_OPT_LEVEL_STRING "unknown"
#endif

_Static_assert(TX_TIMER_TICKS_PER_SECOND == 100,
               "tm_porting_layer_threadx.c assumes 100 ticks per second");

/* Read by TM_CAUSE_INTERRUPT in tm_porting_layer.h. */
volatile uint32_t tm_software_irq_number;
volatile uint32_t tm_software_irq_meifa_value;

/* Each upstream test file defines tm_main(); CMake renames them. */
void tm_main_basic(void);
void tm_main_cooperative(void);
void tm_main_preemptive(void);
void tm_main_interrupt(void);
void tm_main_interrupt_preemption(void);
void tm_main_message(void);
void tm_main_synchronization(void);
void tm_main_memory(void);

void tm_interrupt_handler(void);
void tm_interrupt_preemption_handler(void);

typedef struct {
    const char *name;
    void (*start)(void);
    void (*isr)(void);          /* NULL if the test raises no interrupt */
} tm_test_t;

static const tm_test_t tests[] = {
    { "basic processing",        tm_main_basic,           NULL },
    { "cooperative scheduling",  tm_main_cooperative,     NULL },
    { "preemptive scheduling",   tm_main_preemptive,      NULL },
    { "interrupt processing",    tm_main_interrupt,       tm_interrupt_handler },
    { "interrupt preemption",    tm_main_interrupt_preemption,
                                 tm_interrupt_preemption_handler },
    { "message processing",      tm_main_message,         NULL },
    { "synchronization",         tm_main_synchronization, NULL },
    { "memory allocation",       tm_main_memory,          NULL },
};
#define TEST_COUNT (sizeof tests / sizeof tests[0])

/* Watchdog scratch 0..3 survive a watchdog reboot and are zero after power-on
   or the RUN pin. Scratch 4..7 belong to the boot ROM. */
#define STATE_MAGIC 0x544D0000u

static uint32_t test_index;

static TX_THREAD supervisor;
static ULONG supervisor_stack[512];

/* Priority 1: ends the test just after the last report has been printed. */
static void supervisor_entry(ULONG arg)
{
    (void)arg;
    tx_thread_sleep(TM_CYCLES * TM_TEST_DURATION * TX_TIMER_TICKS_PER_SECOND
                    + TX_TIMER_TICKS_PER_SECOND);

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

void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    const tm_test_t *t = &tests[test_index];

    if (t->isr) {
        setup_software_irq(t->isr);
    }

    t->start();     /* creates the test's threads and objects */

    tx_thread_create(&supervisor, "supervisor", supervisor_entry, 0,
                     supervisor_stack, sizeof supervisor_stack,
                     1, 1, TX_NO_TIME_SLICE, TX_AUTO_START);
}

int main(void)
{
    stdio_init_all();

    /* USB re-enumerates after every reboot, so wait for the terminal each time. */
    sleep_ms(500);

    uint32_t state = watchdog_hw->scratch[0];
    test_index = ((state & 0xFFFF0000u) == STATE_MAGIC) ? (state & 0xFFFFu) : 0;

    if (test_index >= TEST_COUNT) {
        watchdog_hw->scratch[0] = 0;    /* next manual reset starts over */
        printf("=== all Thread-Metric tests done ===\n");
        for (;;) __asm volatile ("wfi"); // both ARM and RISC-V instruction, wait for interrupt
    }
#if defined(__riscv)
    const char *arch = "Hazard3 (RISC-V)";
#else
    const char *arch = "Cortex-M33";
#endif

    if (test_index == 0) {
        printf("clk_sys=%lu ticks_per_second=%u duration=%u\n",
            (unsigned long)clock_get_hz(clk_sys),
            (unsigned)TX_TIMER_TICKS_PER_SECOND, (unsigned)TM_TEST_DURATION);
        printf("ThreadX %u.%u.%u commit: %s\nCompiler: %s\nCore: %s Optimization: %s\n",
            (unsigned)THREADX_MAJOR_VERSION, (unsigned)THREADX_MINOR_VERSION,
            (unsigned)THREADX_PATCH_VERSION, THREADX_COMMIT, __VERSION__, arch,
            TM_OPT_LEVEL_STRING);
    }


    printf("\n=== [%lu/%u] %s ===\n", (unsigned long)(test_index + 1),
           (unsigned)TEST_COUNT, tests[test_index].name);
    stdio_flush();


    tx_kernel_enter();
    return 0;
}