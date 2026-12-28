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

extern unsigned int tm_irq;      /* spare IRQ, claimed in main.c */

static inline void tm_cause_interrupt(void)
{
    irq_set_pending(tm_irq);

#if defined(__riscv)
    /* Hazard3: taken as soon as the force bit is written and MIE is set. */
    __asm volatile ("" ::: "memory");
#elif defined(__ARM_ARCH)
    /* Cortex-M33: make the ISR run before the next instruction. */
    __asm volatile ("dsb 0xF" ::: "memory");
    __asm volatile ("isb 0xF" ::: "memory");
#else
#error "tm_cause_interrupt: unsupported architecture"
#endif
}

#define TM_CAUSE_INTERRUPT    tm_cause_interrupt();

#endif
