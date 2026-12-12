.syntax unified
.cpu cortex-m7
.thumb

.global pendsv_handler
.global systick_handler

.thumb_set pendsv_handler, __tx_PendSVHandler
.thumb_set systick_handler, __tx_SysTickHandler
