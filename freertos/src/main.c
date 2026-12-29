#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/irq.h"
#include "tm_debug.h"
#include "FreeRTOS.h"
#include "task.h"
#include "tm_api.h"

#ifndef FREERTOS_KERNEL_COMMIT
#define FREERTOS_KERNEL_COMMIT "unknown"
#endif

static unsigned selected;
volatile uint32_t tm_software_irq_number;
volatile uint32_t tm_software_irq_meifa_value;
extern volatile BaseType_t tm_isr_yield_required;

extern void tm_basic_processing_main(void);
extern void tm_cooperative_scheduling_main(void);
extern void tm_preemptive_scheduling_main(void);
extern void tm_interrupt_processing_main(void);
extern void tm_interrupt_preemption_processing_main(void);
extern void tm_message_processing_main(void);
extern void tm_synchronization_processing_main(void);
extern void tm_memory_allocation_main(void);
extern void tm_interrupt_handler(void);
extern void tm_interrupt_preemption_handler(void);

static void (*tests[])(void) = {
    tm_basic_processing_main,
    tm_cooperative_scheduling_main,
    tm_preemptive_scheduling_main,
    tm_interrupt_processing_main,
    tm_interrupt_preemption_processing_main,
    tm_message_processing_main,
    tm_synchronization_processing_main,
    tm_memory_allocation_main,
};

/* Software-triggered spare IRQ used for TM_CAUSE_INTERRUPT.  */
static void tm_software_isr(void)
{
    tm_isr_yield_required = pdFALSE;
    if (selected == 3) tm_interrupt_handler();
    else if (selected == 4) tm_interrupt_preemption_handler();
    portYIELD_FROM_ISR(tm_isr_yield_required);
}

int main(void)
{
    stdio_init_all();
    while (!stdio_usb_connected()) sleep_ms(10);
    tm_debug_report();
    puts("READY: send benchmark index A-H");
    int ch;
    do { ch = getchar_timeout_us(100000); } while (ch < 'A' || ch > 'H');
    selected = (unsigned) (ch - 'A');

    /* Claim a spare IRQ not used by the SDK (stdio_usb claims one too). Default SDK
       priority. On Cortex-M33 it is below configMAX_SYSCALL_INTERRUPT_PRIORITY's
       urgency, so FromISR APIs are legal in the handler.  */
    int irq = user_irq_claim_unused(true);
    tm_software_irq_number = (uint32_t) irq;
    /* Hazard3 MEIFA encoding: window index in bits 4:0, bit within window in 31:16.  */
    tm_software_irq_meifa_value = ((uint32_t) irq / 16u) | ((1u << ((uint32_t) irq % 16u)) << 16);
    irq_set_exclusive_handler((uint) irq, tm_software_isr);
    irq_set_enabled((uint) irq, true);

    printf("START %u clk_sys=%lu ticks_per_second=%u duration=%u\n", selected,
           (unsigned long) clock_get_hz(clk_sys), (unsigned) configTICK_RATE_HZ, TM_TEST_DURATION);
#if defined(__riscv)
    const char *arch = "Hazard3 (RISC-V)";
#else
    const char *arch = "Cortex-M33";
#endif
    printf("FreeRTOS %s commit: %s\nCompiler: %s\nCore: %s Optimization: %s\n", tskKERNEL_VERSION_NUMBER,
           FREERTOS_KERNEL_COMMIT, __VERSION__, arch, TM_OPT_LEVEL_STRING);
    fflush(stdout);

    TM_DEBUG_STAGE(1);
    tests[selected]();
    TM_DEBUG_STAGE(2);
    tm_debug_arm();
    vTaskStartScheduler();
    TM_DEBUG_STAGE(0xEE);
    for (;;) { }
}
