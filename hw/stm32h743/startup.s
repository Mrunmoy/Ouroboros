.syntax unified
.cpu cortex-m7
.thumb

#ifndef SVC_VECTOR
#define SVC_VECTOR svc_handler
#endif
#ifndef PENDSV_VECTOR
#define PENDSV_VECTOR pendsv_handler
#endif
#ifndef SYSTICK_VECTOR
#define SYSTICK_VECTOR systick_handler
#endif

.section .isr_vector, "a", %progbits
.global g_vectors
g_vectors:
    .word _estack
    .word reset_handler + 1
    .word nmi_handler
    .word hardfault_handler
    .word memmanage_handler
    .word busfault_handler
    .word usagefault_handler
    .word 0
    .word 0
    .word 0
    .word 0
    .word SVC_VECTOR
    .word debugmon_handler
    .word 0
    .word PENDSV_VECTOR
    .word SYSTICK_VECTOR
    .rept 54
    .word default_handler
    .endr
    .word tim6_dac_handler
    .word tim7_handler

.global reset_handler
.type reset_handler, %function
.thumb_func
reset_handler:
    ldr r0, =_sidata
    ldr r1, =_sdata
    ldr r2, =_edata
1:
    cmp r1, r2
    bhs 2f
    ldr r3, [r0], #4
    str r3, [r1], #4
    b 1b
2:
    ldr r1, =_sbss
    ldr r2, =_ebss
    movs r3, #0
3:
    cmp r1, r2
    bhs 4f
    str r3, [r1], #4
    b 3b
4:
    ldr r1, =_sdma
    ldr r2, =_edma
5:
    cmp r1, r2
    bhs 6f
    str r3, [r1], #4
    b 5b
6:
    ldr r1, =_sstack
    ldr r2, =_estack
    ldr r3, =0xA5A5A5A5
8:
    cmp r1, r2
    bhs 9f
    str r3, [r1], #4
    b 8b
9:
    ldr r0, =0xE000ED08
    ldr r1, =g_vectors
    str r1, [r0]
    bl init_array
    bl main
7:
    b 7b

.thumb_func
.global default_handler
default_handler:
    b default_handler

.weak nmi_handler
.thumb_set nmi_handler, default_handler
.weak hardfault_handler
.thumb_set hardfault_handler, default_handler
.weak memmanage_handler
.thumb_set memmanage_handler, default_handler
.weak busfault_handler
.thumb_set busfault_handler, default_handler
.weak usagefault_handler
.thumb_set usagefault_handler, default_handler
.weak svc_handler
.thumb_set svc_handler, default_handler
.weak debugmon_handler
.thumb_set debugmon_handler, default_handler
.weak pendsv_handler
.thumb_set pendsv_handler, default_handler
.weak systick_handler
.thumb_set systick_handler, default_handler
.weak tim6_dac_handler
.thumb_set tim6_dac_handler, default_handler
.weak tim7_handler
.thumb_set tim7_handler, default_handler
