.syntax unified
.cpu cortex-m7
.fpu fpv5-d16
.thumb

.global svc_handler
.global pendsv_handler
.global systick_handler

.thumb_set svc_handler, vPortSVCHandler
.thumb_set pendsv_handler, xPortPendSVHandler
.thumb_set systick_handler, xPortSysTickHandler
