/***************************************************************************
 * Copyright (c) 2024 Microsoft Corporation
 * Copyright (c) 2026-present Eclipse ThreadX contributors
 *
 * This program and the accompanying materials are made available under the
 * terms of the MIT License which is available at
 * https://opensource.org/licenses/MIT.
 *
 * SPDX-License-Identifier: MIT
 **************************************************************************/

#ifndef TM_PORTING_LAYER_H
#define TM_PORTING_LAYER_H

#include <stdio.h>
#include "hardware/irq.h"


/* Define the TRAP instruction. This is used by the Interrupt Processing and Interrupt Preemption Processing tests.
   The SVC instruction below is for Cortex-M architectures using IAR tools. This will likely need to be modified
   for different processors and/or development tools.

   Note also that for the Interrupt Processing test there is the assumption that the SVC ISR looks like:

    PUBLIC  SVC_Handler
SVC_Handler:
    PUSH    {lr}
    BL      tm_interrupt_handler
    POP     {lr}
    BX      LR

    And that for the Interrupt Preemption Processing test the SVC ISR looks like:

    PUBLIC  SVC_Handler
SVC_Handler:
    PUSH    {lr}
    BL      tm_interrupt_preemption_handler
    POP     {lr}
    BX      LR

   Again, this is very processor/tool specific so changes are likely needed for non Cortex-M/IAR
   environments.  */

/* TM_CAUSE_INTERRUPT raises a real, synchronous hardware interrupt on a spare IRQ
   (claimed at runtime in main.c). The ThreadX build used "svc #0", but the FreeRTOS
   ports use SVC (Arm) / ecall (RISC-V) themselves, so a software-pended external
   IRQ is used instead. Its handler saves the full interrupted context. */
#if defined(__arm__)
/* Cortex-M33: write the IRQ number to NVIC STIR; DSB+ISB ensure the exception is
   taken before the next instruction. Any resulting switch happens via PendSV. */
extern volatile uint32_t tm_software_irq_number;
#define TM_CAUSE_INTERRUPT                                                    \
    do {                                                                      \
        *(volatile uint32_t *) 0xE000EF00u = tm_software_irq_number;          \
        __asm__ volatile ("dsb 0xF\n\tisb 0xF" ::: "memory");                 \
    } while (0);
#elif defined(__riscv)
/* Hazard3: force the IRQ pending through the MEIFA CSR (0xbe2), exactly as the SDK's
   irq_set_pending() does; the value encodes window index and bit. The interrupt is
   taken at the next instruction boundary. Any resulting switch is done by the
   FreeRTOS RISC-V interrupt handler on exit. */
extern volatile uint32_t tm_software_irq_meifa_value;
#define TM_CAUSE_INTERRUPT                                                    \
    do {                                                                      \
        __asm__ volatile ("csrs 0xbe2, %0" :: "r" (tm_software_irq_meifa_value) : "memory"); \
    } while (0);
#else
#error "Unsupported architecture"
#endif
#endif