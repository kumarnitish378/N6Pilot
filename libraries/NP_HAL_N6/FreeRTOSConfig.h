// SPDX-License-Identifier: GPL-3.0-or-later
/*
  FreeRTOS settings for N6Pilot on STM32N6 (Cortex-M55, port ARM_CM55_NTZ).

  - the firmware runs in the secure state without TrustZone partitioning:
    configENABLE_TRUSTZONE 0, configRUN_FREERTOS_SECURE_ONLY 1
  - static allocation only: no FreeRTOS heap; thread stacks come from a pool
    in NP_HAL_N6/Threads.cpp
  - 1 ms tick: the HAL passes milliseconds straight through as ticks
  - interrupts that call FreeRTOS (..._ISR / FromISR) must have an NVIC
    priority of HAL_N6_IRQ_PRIO_RTOS_MAX (5) or numerically higher (= less
    urgent); priorities 0..4 are never masked by the kernel but must not use it
 */
#pragma once

#if !defined(__ASSEMBLER__)
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
extern uint32_t SystemCoreClock;
void np_freertos_assert(const char *file, int line);
#ifdef __cplusplus
}
#endif
#endif

// ---- Cortex-M55 port ----
#define configENABLE_FPU                        1
#define configENABLE_MVE                        1
#define configENABLE_MPU                        0
#define configENABLE_TRUSTZONE                  0
#define configRUN_FREERTOS_SECURE_ONLY          1
#define configCPU_CLOCK_HZ                      (SystemCoreClock)
#define configPRIO_BITS                         4       // __NVIC_PRIO_BITS on STM32N6
#define HAL_N6_IRQ_PRIO_RTOS_MAX                5
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    (HAL_N6_IRQ_PRIO_RTOS_MAX << (8 - configPRIO_BITS))
#define configKERNEL_INTERRUPT_PRIORITY         (15 << (8 - configPRIO_BITS))

// ---- scheduler ----
#define configNUMBER_OF_CORES                   1
#define configUSE_PREEMPTION                    1
#define configUSE_TIME_SLICING                  1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configTICK_RATE_HZ                      1000
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configMAX_PRIORITIES                    8
#define configMINIMAL_STACK_SIZE                256     // words, idle task
#define configMAX_TASK_NAME_LEN                 12
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TASK_NOTIFICATIONS            1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES   1

// ---- memory ----
#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        0
#define configKERNEL_PROVIDED_STATIC_MEMORY     1       // idle task stack/TCB
#define configUSE_NEWLIB_REENTRANT              1       // per-thread errno / printf state
#define configSTACK_DEPTH_TYPE                  uint32_t

// ---- features ----
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configUSE_QUEUE_SETS                    0
#define configUSE_TIMERS                        0
#define configUSE_CO_ROUTINES                   0
#define configQUEUE_REGISTRY_SIZE               0
#define configUSE_TRACE_FACILITY                0
#define configGENERATE_RUN_TIME_STATS           0

// ---- hooks / checks ----
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     1       // keeps the 64-bit time base up to date
#define configUSE_MALLOC_FAILED_HOOK            0
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configASSERT(x)                         do { if (!(x)) { np_freertos_assert(__FILE__, __LINE__); } } while (0)

// ---- API ----
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskDelayUntil                 1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
