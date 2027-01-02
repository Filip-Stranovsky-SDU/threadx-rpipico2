    .section .data
    .global __tx_free_memory_start
__tx_free_memory_start:

    .section .text.trap_entry
    .align 4
    .global trap_entry
    .extern _tx_thread_context_save
    .extern _tx_thread_context_restore
    .extern trap_handler

trap_entry:
    addi sp, sp, -128
    sw   ra, 112(sp)
    call _tx_thread_context_save
    csrr a0, mcause
    csrr a1, mepc
    csrr a2, mtval
    addi sp, sp, -4
    sw   ra, 0(sp)
    call trap_handler
    lw   ra, 0(sp)
    addi sp, sp, 4
    call _tx_thread_context_restore
1:
    wfi
    j    1b
