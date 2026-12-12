.syntax unified
.cpu cortex-m7
.thumb

.global _tx_initialize_low_level
.thumb_func
_tx_initialize_low_level:
    cpsid i
    ldr r0, =_tx_thread_system_stack_ptr
    ldr r1, =_estack
    str r1, [r0]
    ldr r0, =_tx_initialize_unused_memory
    ldr r1, =_ebss
    str r1, [r0]
    ldr r0, =0xE000E000
    ldr r1, =399999
    str r1, [r0, #0x14]
    movs r1, #0
    str r1, [r0, #0x18]
    movs r1, #7
    str r1, [r0, #0x10]
    ldr r1, =0xFF000000
    str r1, [r0, #0xD1C]
    ldr r1, =0x40FF0000
    str r1, [r0, #0xD20]
    bx lr

.global __tx_SysTickHandler
.thumb_func
__tx_SysTickHandler:
    push {r0, lr}
    bl _tx_timer_interrupt
    pop {r0, lr}
    bx lr
