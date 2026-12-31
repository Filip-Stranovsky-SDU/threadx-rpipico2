/**************************************************************************/
/**                                                                       */
/** Thread-Metric Component                                               */
/**                                                                       */
/**   Porting Layer (FreeRTOS, RP2350)                                    */
/**                                                                       */
/**   Modelled on the upstream ThreadX example porting layer used for the */
/**   ThreadX runs, with the same object counts and sizes.                */
/**                                                                       */
/**************************************************************************/

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "tm_api.h"
#include "tm_debug.h"


/* Define FreeRTOS mapping constants (same as the ThreadX layer).  */

#define TM_FREERTOS_MAX_THREADS          10
#define TM_FREERTOS_MAX_QUEUES           1
#define TM_FREERTOS_MAX_SEMAPHORES       1
#define TM_FREERTOS_MAX_MEMORY_POOLS     1

/* Stack size in bytes, same as ThreadX (4096). FreeRTOS takes words.  */
#define TM_FREERTOS_THREAD_STACK_SIZE    4096
#define TM_FREERTOS_STACK_WORDS          (TM_FREERTOS_THREAD_STACK_SIZE / sizeof(StackType_t))

/* Queue: ThreadX used a 200-byte area of 16-byte (TX_4_ULONG) messages = 12 messages.  */
#define TM_FREERTOS_QUEUE_SIZE           200
#define TM_FREERTOS_QUEUE_MSG_SIZE       16
#define TM_FREERTOS_QUEUE_LENGTH         (TM_FREERTOS_QUEUE_SIZE / TM_FREERTOS_QUEUE_MSG_SIZE)

/* Memory "pool": 128-byte blocks.  FreeRTOS has no fixed-size block pool; the
   kernel's allocator (heap_4) is used for allocate/release.  */
#define TM_FREERTOS_BLOCK_SIZE           128

#define TM_FREERTOS_TICKS_PER_SECOND     configTICK_RATE_HZ


/* Thread-Metric priorities: 1 (highest) .. 31 (lowest).
   FreeRTOS priorities: larger is higher, 0 is the idle task.  */
#define TM_TO_FREERTOS_PRIORITY(p)       ((UBaseType_t) (configMAX_PRIORITIES - (p)))


/* FreeRTOS data structures.  */

static StaticTask_t      tm_thread_tcb_array[TM_FREERTOS_MAX_THREADS];
static TaskHandle_t      tm_thread_array[TM_FREERTOS_MAX_THREADS];
static StaticQueue_t     tm_queue_cb_array[TM_FREERTOS_MAX_QUEUES];
static QueueHandle_t     tm_queue_array[TM_FREERTOS_MAX_QUEUES];
static StaticSemaphore_t tm_semaphore_cb_array[TM_FREERTOS_MAX_SEMAPHORES];
static SemaphoreHandle_t tm_semaphore_array[TM_FREERTOS_MAX_SEMAPHORES];

static StackType_t       tm_thread_stack_area[TM_FREERTOS_MAX_THREADS][TM_FREERTOS_STACK_WORDS] __attribute__((aligned(8)));
static uint8_t           tm_queue_memory_area[TM_FREERTOS_MAX_QUEUES][TM_FREERTOS_QUEUE_LENGTH * TM_FREERTOS_QUEUE_MSG_SIZE] __attribute__((aligned(8)));

static void             *tm_thread_entry_functions[TM_FREERTOS_MAX_THREADS];

void                   (*tm_initialization_function)(void);

/* Set by *FromISR calls made from the test interrupt handler; consumed by the
   ISR wrapper (tm_software_isr) which requests the context switch on exit.  */
volatile BaseType_t      tm_isr_yield_required;

static void tm_thread_entry(void *thread_input);


/* ISR context check from the port: IPSR on Cortex-M33, MEICONTEXT on Hazard3.  */
static inline int tm_in_isr(void)
{
    return portCHECK_IF_IN_ISR();
}


/* Startup guard task.
   Thread-Metric creates and resumes its threads from the test initialization function,
   before the scheduler starts (as ThreadX does from tx_application_define). FreeRTOS's
   vTaskResume requests a context switch when the resumed task has a higher priority
   than pxCurrentTCB, even before the scheduler runs; at that point the ports have not
   installed their handlers yet (Cortex-M33: PendSV at priority 0 runs the SDK default
   handler; Hazard3: ecall traps to the SDK default handler), so the request faults.
   Creating this task first, at the highest priority, makes it pxCurrentTCB during
   initialization, so no pre-scheduler resume ever requests a switch. When the scheduler
   starts it runs once and suspends itself permanently, before any test thread runs.
   It is not involved in any measured operation.  */
static StaticTask_t      tm_guard_tcb;
static StackType_t       tm_guard_stack[256] __attribute__((aligned(8)));

static void tm_guard_entry(void *unused)
{
    (void) unused;
    for (;;)
        vTaskSuspend(NULL);
}


/* Called from main before the scheduler starts (as tx_application_define does).  */
void  tm_initialize(void (*test_initialization_function)(void))
{
    xTaskCreateStatic(tm_guard_entry, "guard", sizeof(tm_guard_stack) / sizeof(StackType_t), NULL,
                      configMAX_PRIORITIES - 1, tm_guard_stack, &tm_guard_tcb);

    tm_initialization_function =  test_initialization_function;
    (tm_initialization_function)();
}


int  tm_thread_create(int thread_id, int priority, void (*entry_function)(void))
{
    TM_DEBUG_STAGE(0x100 + thread_id);
    tm_thread_entry_functions[thread_id] =  (void *) entry_function;

    tm_thread_array[thread_id] =  xTaskCreateStatic(tm_thread_entry, "TM", TM_FREERTOS_STACK_WORDS,
                                                    (void *) (intptr_t) thread_id,
                                                    TM_TO_FREERTOS_PRIORITY(priority),
                                                    tm_thread_stack_area[thread_id],
                                                    &tm_thread_tcb_array[thread_id]);
    if (tm_thread_array[thread_id] == NULL)
        return(TM_ERROR);

    /* Equivalent of TX_DONT_START: created threads start suspended.  */
    TM_DEBUG_STAGE(0x180 + thread_id);
    vTaskSuspend(tm_thread_array[thread_id]);
    TM_DEBUG_STAGE(0x1C0 + thread_id);
    return(TM_SUCCESS);
}


int  tm_thread_resume(int thread_id)
{
    if (tm_in_isr())
    {
        if (xTaskResumeFromISR(tm_thread_array[thread_id]) == pdTRUE)
            tm_isr_yield_required =  pdTRUE;
    }
    else
    {
        TM_DEBUG_STAGE(0x200 + thread_id);
        vTaskResume(tm_thread_array[thread_id]);
        TM_DEBUG_STAGE(0x240 + thread_id);
    }
    return(TM_SUCCESS);
}


int  tm_thread_suspend(int thread_id)
{
    vTaskSuspend(tm_thread_array[thread_id]);
    return(TM_SUCCESS);
}


void tm_thread_relinquish(void)
{
    taskYIELD();
}


void tm_thread_sleep(int seconds)
{
    TM_DEBUG_STAGE(0x400);
    vTaskDelay(((TickType_t) seconds) * TM_FREERTOS_TICKS_PER_SECOND);
    TM_DEBUG_STAGE(0x401);
}


int  tm_queue_create(int queue_id)
{
    tm_queue_array[queue_id] =  xQueueCreateStatic(TM_FREERTOS_QUEUE_LENGTH, TM_FREERTOS_QUEUE_MSG_SIZE,
                                                   tm_queue_memory_area[queue_id], &tm_queue_cb_array[queue_id]);
    return (tm_queue_array[queue_id] != NULL) ? TM_SUCCESS : TM_ERROR;
}


int  tm_queue_send(int queue_id, unsigned long *message_ptr)
{
BaseType_t  status;

    if (tm_in_isr())
    {
        BaseType_t woken = pdFALSE;
        status =  xQueueSendFromISR(tm_queue_array[queue_id], message_ptr, &woken);
        if (woken) tm_isr_yield_required =  pdTRUE;
    }
    else
        status =  xQueueSend(tm_queue_array[queue_id], message_ptr, 0);

    return (status == pdPASS) ? TM_SUCCESS : TM_ERROR;
}


int  tm_queue_receive(int queue_id, unsigned long *message_ptr)
{
BaseType_t  status;

    if (tm_in_isr())
    {
        BaseType_t woken = pdFALSE;
        status =  xQueueReceiveFromISR(tm_queue_array[queue_id], message_ptr, &woken);
        if (woken) tm_isr_yield_required =  pdTRUE;
    }
    else
        status =  xQueueReceive(tm_queue_array[queue_id], message_ptr, 0);

    return (status == pdPASS) ? TM_SUCCESS : TM_ERROR;
}


/* ThreadX semaphores are counting semaphores with no upper bound; created with count 1.  */
int  tm_semaphore_create(int semaphore_id)
{
    tm_semaphore_array[semaphore_id] =  xSemaphoreCreateCountingStatic(0xFFFFFFFFu, 1,
                                                                       &tm_semaphore_cb_array[semaphore_id]);
    return (tm_semaphore_array[semaphore_id] != NULL) ? TM_SUCCESS : TM_ERROR;
}


int  tm_semaphore_get(int semaphore_id)
{
BaseType_t  status;

    if (tm_in_isr())
    {
        BaseType_t woken = pdFALSE;
        status =  xSemaphoreTakeFromISR(tm_semaphore_array[semaphore_id], &woken);
        if (woken) tm_isr_yield_required =  pdTRUE;
    }
    else
        status =  xSemaphoreTake(tm_semaphore_array[semaphore_id], 0);

    return (status == pdPASS) ? TM_SUCCESS : TM_ERROR;
}


int  tm_semaphore_put(int semaphore_id)
{
BaseType_t  status;

    if (tm_in_isr())
    {
        BaseType_t woken = pdFALSE;
        status =  xSemaphoreGiveFromISR(tm_semaphore_array[semaphore_id], &woken);
        if (woken) tm_isr_yield_required =  pdTRUE;
    }
    else
        status =  xSemaphoreGive(tm_semaphore_array[semaphore_id]);

    return (status == pdPASS) ? TM_SUCCESS : TM_ERROR;
}


int  tm_memory_pool_create(int pool_id)
{
    (void) pool_id;
    return(TM_SUCCESS);
}


int  tm_memory_pool_allocate(int pool_id, unsigned char **memory_ptr)
{
    (void) pool_id;
    *memory_ptr =  (unsigned char *) pvPortMalloc(TM_FREERTOS_BLOCK_SIZE);
    return (*memory_ptr != NULL) ? TM_SUCCESS : TM_ERROR;
}


int  tm_memory_pool_deallocate(int pool_id, unsigned char *memory_ptr)
{
    (void) pool_id;
    if (memory_ptr == NULL)
        return(TM_ERROR);
    vPortFree(memory_ptr);
    return(TM_SUCCESS);
}


static void tm_thread_entry(void *thread_input)
{
void (*entry_function)(void);

#if TM_DEBUG
    { extern volatile uint32_t tm_debug_entries; tm_debug_entries++; }
#endif
    TM_DEBUG_STAGE(0x300 + (intptr_t) thread_input);
    entry_function =  (void (*)(void)) tm_thread_entry_functions[(intptr_t) thread_input];
    (entry_function)();

    /* Thread-Metric entries that return (on error) simply stop.  */
    vTaskSuspend(NULL);
}
