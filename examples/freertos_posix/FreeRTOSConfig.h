/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Mrunmoy <mrumoy@gmail.com> */

#ifndef OUROBOROS_FREERTOS_CONFIG_H
#define OUROBOROS_FREERTOS_CONFIG_H

#define configUSE_PREEMPTION 1
#define configUSE_IDLE_HOOK 0
#define configUSE_TICK_HOOK 0
#define configUSE_TIMERS 0
#define configUSE_MUTEXES 0
#define configUSE_16_BIT_TICKS 0
#define configCPU_CLOCK_HZ 1000000000
#define configTICK_RATE_HZ 1000
#define configMAX_PRIORITIES 5
#define configMINIMAL_STACK_SIZE 8192
#define configTOTAL_HEAP_SIZE (256 * 1024)
#define configMAX_TASK_NAME_LEN 16
#define configIDLE_SHOULD_YIELD 1
#define configSUPPORT_DYNAMIC_ALLOCATION 1
#define configSUPPORT_STATIC_ALLOCATION 0
#define configUSE_TIME_SLICING 1
#define INCLUDE_vTaskDelay 1
#define INCLUDE_vTaskDelete 1
#define INCLUDE_vTaskSuspend 1
#define configASSERT(expression)                                                                   \
    do                                                                                             \
    {                                                                                              \
        if ((expression) == 0)                                                                     \
        {                                                                                          \
            for (;;)                                                                               \
            {                                                                                      \
            }                                                                                      \
        }                                                                                          \
    } while (0)

#endif
