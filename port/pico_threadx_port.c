#include <stdint.h>
#include "tx_api.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"

#define SYST_CSR (*(volatile uint32_t *)0xE000E010u)
#define SYST_RVR (*(volatile uint32_t *)0xE000E014u)
#define SYST_CVR (*(volatile uint32_t *)0xE000E018u)
#define SHPR3    (*(volatile uint32_t *)0xE000ED20u)

extern void _tx_timer_interrupt(void);
extern void *_tx_initialize_unused_memory;
extern void *_tx_thread_system_stack_ptr;
extern char __StackTop[];
extern char __HeapLimit[];

void _tx_initialize_low_level(void) {
    _tx_initialize_unused_memory = __HeapLimit;
    _tx_thread_system_stack_ptr  = __StackTop;

    SYST_CSR = 0;
    SYST_RVR = clock_get_hz(clk_sys) / TX_TIMER_TICKS_PER_SECOND - 1;
    SYST_CVR = 0;

    // PendSV (bits 23:16) lowest, SysTick (bits 31:24) just above
    SHPR3 = (SHPR3 & 0x0000FFFFu) | (0xFFu << 16) | (0x40u << 24);

    SYST_CSR = 0x7;  // enable | tick interrupt | processor clock
}

// SDK vector name; ThreadX's own timer handler
void isr_systick(void) {
    _tx_timer_interrupt();
}
void _tx_thread_secure_stack_initialize(void) {
    
}