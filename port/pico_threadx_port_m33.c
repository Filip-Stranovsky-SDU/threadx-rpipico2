#include <stdint.h>
#include "tx_api.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"

#define SYST_CSR (*(volatile uint32_t *)0xE000E010u)
#define SYST_RVR (*(volatile uint32_t *)0xE000E014u)

#define SHPR1    (*(volatile uint32_t *)0xE000ED18u)
#define SHPR2    (*(volatile uint32_t *)0xE000ED1Cu)
#define SHPR3    (*(volatile uint32_t *)0xE000ED20u)


extern void _tx_timer_interrupt(void);
extern void *_tx_initialize_unused_memory;
extern void *_tx_thread_system_stack_ptr;
extern char __StackTop[];
extern char __HeapLimit[];
extern char __end__[];

void _tx_initialize_low_level(void) {
    _tx_initialize_unused_memory = __end__;
    _tx_thread_system_stack_ptr  = __StackTop;

    SYST_CSR = 0x7;  // Setup SysTick Control Enable Value
    SYST_RVR = clock_get_hz(clk_sys) / TX_TIMER_TICKS_PER_SECOND - 1;

    // COPIED FROM tx_initialize_low_level.S
    /* Configure handler priorities.  */
    SHPR1 = 0x00000000; // Rsrv, UsgF, BusF, MemM
    SHPR2 = 0xFF000000; // SVCl, Rsrv, Rsrv, Rsrv
    SHPR3 = 0x40FF0000; // SysT, PnSV, Rsrv, DbgM

}

// SDK vector name; ThreadX's own timer handler
void isr_systick(void) {
    _tx_timer_interrupt();
}
void _tx_thread_secure_stack_initialize(void) {
    
}