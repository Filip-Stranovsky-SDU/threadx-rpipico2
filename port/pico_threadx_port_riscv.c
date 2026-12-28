#include <stdint.h>
#include <stdio.h>
#include "tx_api.h"
#include "pico/stdlib.h"
#include "hardware/structs/sio.h"
#include "hardware/irq.h"
#include "hardware/timer.h"
#include "hardware/riscv.h"        // riscv_set_csr / riscv_clear_csr / riscv_write_csr
#include "hardware/regs/rvcsr.h" 
#include "hardware/riscv_platform_timer.h"

// mcause helpers
#define MCAUSE_INT_BIT          ((uintptr_t)1 << (__riscv_xlen - 1))
#define OS_IS_INTERRUPT(mcause) ((mcause) & MCAUSE_INT_BIT)
#define OS_IS_EXT_INT(mcause)   ((mcause) == (MCAUSE_INT_BIT | 11u))
#define OS_IS_TICK_INT(mcause)  ((mcause) == (MCAUSE_INT_BIT | 7u))
#define OS_IS_SOFT_INT(mcause)  ((mcause) == (MCAUSE_INT_BIT | 3u))


#define MTIME_HZ     1000000u   /* verify against your SDK's tick setup */
#define TICK_COUNTS  (MTIME_HZ / TX_TIMER_TICKS_PER_SECOND)
#define TICK_US (1000000u / TX_TIMER_TICKS_PER_SECOND)
_Static_assert(TX_TIMER_TICKS_PER_SECOND > 0 && TX_TIMER_TICKS_PER_SECOND <= 1000000u &&
               (1000000u % TX_TIMER_TICKS_PER_SECOND) == 0,
               "TX_TIMER_TICKS_PER_SECOND must divide 1,000,000 evenly");

#define TICK_ALARM_NUM 0u


extern void _tx_timer_interrupt(void);
extern void *_tx_initialize_unused_memory;
extern void *_tx_thread_system_stack_ptr;
extern char  __StackTop[];
extern char  __end__[];
extern void  trap_entry(void);

enum {
    FATAL_IRQ_DISPATCH = 1,   /* 100 ms: no handler for a pending external IRQ */
    FATAL_UNHANDLED_INT = 2,  /* 200 ms: non-external interrupt (timer/software) */
    FATAL_EXCEPTION = 3,      /* 300 ms: synchronous exception, see crash_mcause */
};

volatile uint32_t  crash_reason;
volatile uintptr_t crash_mcause;
volatile uintptr_t crash_mepc;
volatile uintptr_t crash_mtval;

volatile uint32_t *debug_timerawl = &timer_hw->timerawl;
volatile uint32_t *debug_alarm0  = &timer_hw->alarm[0];
volatile uint32_t *debug_inte    = &timer_hw->inte;
volatile uint32_t *debug_intr    = &timer_hw->intr;

static void __attribute__((noreturn))
fatal(uint32_t reason, uintptr_t mcause, uintptr_t mepc, uintptr_t mtval)
{
    riscv_clear_csr(RVCSR_MSTATUS_OFFSET, RVCSR_MSTATUS_MIE_BITS);

    crash_reason = reason;
    crash_mcause = mcause;
    crash_mepc   = mepc;
    crash_mtval  = mtval;

#ifdef PICO_DEFAULT_LED_PIN
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    for (;;) {
        gpio_xor_mask(1u << PICO_DEFAULT_LED_PIN);
        busy_wait_us(100000u * reason);
    }
#else
    for (;;) { __asm volatile("nop"); }
#endif
}

/* ---- Tick: TIMER0 alarm 0, an ordinary SDK IRQ ---- */
static void tick_isr(void) {
    timer_hw->intr = 1u << TICK_ALARM_NUM;
    uint32_t next = timer_hw->alarm[TICK_ALARM_NUM] + TICK_US;
    uint32_t now  = timer_hw->timerawl;
    if ((int32_t)(next - now) < 5) {
        next = now + TICK_US;
    }
    timer_hw->alarm[TICK_ALARM_NUM] = next;
    _tx_timer_interrupt();
}

/* mtvec must keep pointing at the SDK's vector table, because hardware_irq
   finds its handler table through it. So redirect only the external IRQ slot
   (cause 11), where the SDK has its dispatcher inline, with `j trap_entry`. */
static void hook_external_irq(void)
{
    uint32_t *vectors = (uint32_t *)(riscv_read_csr(RVCSR_MTVEC_OFFSET) & ~3u);
    uint32_t off = (uint32_t)(uintptr_t)trap_entry - (uint32_t)(uintptr_t)&vectors[11];

    /* encode `jal x0, off` (J-type immediate) */
    vectors[11] = 0x6fu | (off & 0x000ff000u) | ((off & 0x00000800u) << 9)
                        | ((off & 0x000007feu) << 20) | ((off & 0x00100000u) << 11);
    __asm volatile ("fence.i" ::: "memory");
}

/* Called from _tx_initialize_low_level */
static void board_init(void)
{
    hardware_alarm_claim(TICK_ALARM_NUM);    /* panics if something else owns it */
    hw_clear_bits(&timer_hw->intr, 1u << TICK_ALARM_NUM);
    hw_set_bits(&timer_hw->inte, 1u << TICK_ALARM_NUM);
    irq_set_enabled(TIMER0_IRQ_0, true);
    timer_hw->alarm[TICK_ALARM_NUM] = timer_hw->timerawl + TICK_US;
}
 
/* ---- External IRQ dispatch (Xh3irq) ---- */
static int xh3irq_dispatch(void)
{
    uint32_t v = riscv_read_csr(RVCSR_MEINEXT_OFFSET);
    if (v & 0x80000000u) {
        return 0;                                        /* nothing pending */
    }
 
    uint irq = (v >> 2) & 0x1FFu;
    if (irq == TIMER0_IRQ_0) {
        irq_clear(irq);
        tick_isr();
        return 0;
    }

    /* Software-forced IRQs (irq_set_pending), such as TinyUSB's low-priority
       worker IRQ, must have their force bit cleared or they re-trap forever.
       Harmless for level-sensitive hardware IRQs. Clear BEFORE running the
       handler so a re-pend from inside it isn't lost. */
    irq_clear(irq);
 
    irq_handler_t h = irq_get_vtable_handler(irq);
    if (!h) {
        return -1;
    }
    h();
    return 0;
}


void trap_handler(uintptr_t mcause, uintptr_t mepc, uintptr_t mtval)
{
    
    static volatile uintptr_t last_mepc;
    static volatile uint32_t  last_mstatus;
    last_mepc = mepc;
    asm volatile("csrr %0, mstatus" : "=r"(last_mstatus));
    if (OS_IS_INTERRUPT(mcause))
    {

        if (OS_IS_EXT_INT(mcause))
        {
            if (xh3irq_dispatch() != 0) {
                fatal(FATAL_IRQ_DISPATCH, mcause, mepc, mtval);
            }
            riscv_write_csr(0xbe5, 0);
            return;
        }
        else
        {
            printf("[INTERRUPT]: unhandled interrupt!");
            while (1) ;
        }
    }
    else
    {
        fatal(OS_IS_INTERRUPT(mcause) ? FATAL_UNHANDLED_INT : FATAL_EXCEPTION,
        mcause, mepc, mtval);
    }
}

void _tx_initialize_low_level(void)
{
    riscv_clear_csr(RVCSR_MSTATUS_OFFSET, RVCSR_MSTATUS_MIE_BITS);

    _tx_thread_system_stack_ptr  = __StackTop;
    _tx_initialize_unused_memory = __end__;

    // MPP = M-mode (both bits set) and MPIE
    riscv_set_csr(RVCSR_MSTATUS_OFFSET,
                  RVCSR_MSTATUS_MPP_BITS | RVCSR_MSTATUS_MPIE_BITS);
    
    
    hook_external_irq();

    riscv_clear_csr(RVCSR_MIE_OFFSET, RVCSR_MIE_MTIE_BITS | RVCSR_MIE_MSIE_BITS);
    riscv_set_csr(RVCSR_MIE_OFFSET, RVCSR_MIE_MEIE_BITS);
 
    board_init();
}