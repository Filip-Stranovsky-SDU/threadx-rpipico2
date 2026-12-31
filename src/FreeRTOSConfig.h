#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/* Thread-Metric configuration for FreeRTOS on RP2350 (Pico 2), Cortex-M33 or Hazard3, single core.
   Chosen to mirror the ThreadX benchmark build: 100 Hz tick, no time slicing,
   no runtime error checking (no configASSERT), no stack overflow checking, no tracing. */

/* Scheduler */
#define configUSE_PREEMPTION                    1
#define configUSE_TIME_SLICING                  0   /* ThreadX threads use TX_NO_TIME_SLICE */
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configUSE_TICKLESS_IDLE                 0
#define configTICK_RATE_HZ                      ( ( TickType_t ) 100 )  /* = TX_TIMER_TICKS_PER_SECOND */
#define configMAX_PRIORITIES                    32
#define configMINIMAL_STACK_SIZE                ( configSTACK_DEPTH_TYPE ) 256
#define configMAX_TASK_NAME_LEN                 16
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                 1

/* Synchronization */
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configUSE_TASK_NOTIFICATIONS            1
#define configQUEUE_REGISTRY_SIZE               0
#define configUSE_QUEUE_SETS                    0
#define configUSE_NEWLIB_REENTRANT              0
#define configENABLE_BACKWARD_COMPATIBILITY     1
#define configSTACK_DEPTH_TYPE                  uint32_t
#define configMESSAGE_BUFFER_LENGTH_TYPE        size_t

/* Memory: Thread-Metric objects are static; the "memory pool" test uses heap_4. */
#define configSUPPORT_STATIC_ALLOCATION         1
#define configKERNEL_PROVIDED_STATIC_MEMORY     1
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configTOTAL_HEAP_SIZE                   ( 32 * 1024 )
#define configAPPLICATION_ALLOCATED_HEAP        0

/* Hooks: all off */
#define configUSE_IDLE_HOOK                     0
#ifdef TM_DEBUG
#define configUSE_TICK_HOOK                     TM_DEBUG
#else
#define configUSE_TICK_HOOK                     0
#endif
#define configCHECK_FOR_STACK_OVERFLOW          0
#define configUSE_MALLOC_FAILED_HOOK            0
#define configUSE_DAEMON_TASK_STARTUP_HOOK      0

/* Run-time stats / tracing: off */
#define configGENERATE_RUN_TIME_STATS           0
#define configUSE_TRACE_FACILITY                0
#define configUSE_STATS_FORMATTING_FUNCTIONS    0

/* Co-routines: off. Software timers: required by the Pico SDK sync interop
   (xTimerPendFunctionCallFromISR); no timers are created, so the daemon stays blocked. */
#define configUSE_CO_ROUTINES                   0
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               ( configMAX_PRIORITIES - 1 )
#define configTIMER_QUEUE_LENGTH                10
#define configTIMER_TASK_STACK_DEPTH            1024

#if defined(__arm__)
/* Interrupt nesting: BASEPRI threshold (only tested value for this port) */
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    16

/* Armv8-M: RP2040-like model, secure-only, no MPU, no TrustZone, FPU context saved */
#define configENABLE_MPU                        0
#define configENABLE_TRUSTZONE                  0
#define configRUN_FREERTOS_SECURE_ONLY          1
#define configENABLE_FPU                        1
#endif /* __arm__ (Hazard3 has no FPU; the RP2350 RISC-V port needs none of these) */

/* Single core, to compare against single-core ThreadX */
#define configNUMBER_OF_CORES                   1
#define configTICK_CORE                         0
#define configRUN_MULTIPLE_PRIORITIES           0
#define configUSE_CORE_AFFINITY                 0
#define configUSE_PASSIVE_IDLE_HOOK             0

/* RP2350 / Pico SDK specific */
/* TM_PICO_INTEROP (CMake option): SDK sync/time interop. When enabled, SDK mutex
   releases in IRQs (e.g. the USB stdio background IRQ) wake the timer task through
   xEventGroupSetBitsFromISR, preempting the measured threads. */
#ifndef TM_PICO_INTEROP
#define TM_PICO_INTEROP                         1
#endif
#define configSUPPORT_PICO_SYNC_INTEROP         TM_PICO_INTEROP
#define configSUPPORT_PICO_TIME_INTEROP         TM_PICO_INTEROP

/* configASSERT compiled out: equivalent to ThreadX TX_DISABLE_ERROR_CHECKING.
   (Defined as a no-op because this port's portmacro.h references it.) */
#define configASSERT( x )                       ( ( void ) 0 )

/* API inclusion */
#define INCLUDE_vTaskPrioritySet                0
#define INCLUDE_uxTaskPriorityGet               0
#define INCLUDE_vTaskDelete                     0
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_xResumeFromISR                  1
#define INCLUDE_vTaskDelayUntil                 0
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     0
#define INCLUDE_xTaskGetIdleTaskHandle          0
#define INCLUDE_eTaskGetState                   0
#define INCLUDE_xTimerPendFunctionCall          1
#define INCLUDE_xTaskAbortDelay                 0
#define INCLUDE_xTaskGetHandle                  0
#define INCLUDE_xTaskResumeFromISR              1
#define INCLUDE_xQueueGetMutexHolder            1

#endif /* FREERTOS_CONFIG_H */
