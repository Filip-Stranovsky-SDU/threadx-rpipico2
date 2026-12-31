#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#if LIB_PICO_STDIO_USB
#include "pico/stdio_usb.h"
#endif
#include "tx_api.h"

/* ------------------------------------------------------------------ */
/* Configuration                                                       */
/* ------------------------------------------------------------------ */
#define POOL_SIZE        (48 * 1024)   /* ThreadX byte pool, taken from malloc once   */
#define QUEUE_DEPTH      8             /* messages the queue can hold                 */
#define MSG_BLOCKS       12            /* blocks in the message block pool            */
#define BURST_SIZE       14            /* > QUEUE_DEPTH on purpose, to force drops    */
#define STATS_PERIOD_MS  2000

#define MS_TO_TICKS(ms)  (((ms) * TX_TIMER_TICKS_PER_SECOND) / 1000U ? \
                          ((ms) * TX_TIMER_TICKS_PER_SECOND) / 1000U : 1U)

#define FLAG_STATS       0x01u         /* set by the software timer */

/* Queue messages carry a pointer, so a pointer must fit in one ULONG (true on Cortex-M33) */
_Static_assert(sizeof(void *) == sizeof(ULONG), "pointer does not fit in a ULONG");

/* ------------------------------------------------------------------ */
/* Types and globals                                                   */
/* ------------------------------------------------------------------ */
typedef struct {
    ULONG seq;
    ULONG created_tick;
    ULONG payload[4];
} msg_t;

typedef struct {                       /* each field is written by one thread only */
    volatile ULONG sent;
    volatile ULONG dropped_pool;
    volatile ULONG dropped_queue;
    volatile ULONG processed;
    volatile ULONG max_latency_ticks;
} stats_t;

static stats_t stats;

static TX_BYTE_POOL   main_pool;
static TX_BLOCK_POOL  msg_pool;
static TX_QUEUE       msg_queue;
static TX_MUTEX       print_mutex;
static TX_SEMAPHORE   activity_sem;
static TX_EVENT_FLAGS_GROUP events;
static TX_TIMER      *stats_timer;     /* allocated from the byte pool */

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

#define CHECK(call) do { UINT _s = (call); if (_s != TX_SUCCESS) { \
    printf("ThreadX error 0x%02X at %s:%d\n", _s, __FILE__, __LINE__); panic(#call); } } while (0)

/* printf that doesn't interleave between threads */
static void tprintf(const char *fmt, ...)
{
    va_list ap;
    tx_mutex_get(&print_mutex, TX_WAIT_FOREVER);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    tx_mutex_put(&print_mutex);
}

static void wait_for_console(void)
{
    #if LIB_PICO_STDIO_USB
    while (!stdio_usb_connected()) {
        tx_thread_sleep(MS_TO_TICKS(50));
    }
    #endif
}

/* Allocate from the ThreadX byte pool, or panic */
static void *pool_alloc(ULONG size)
{
    VOID *p = NULL;
    CHECK(tx_byte_allocate(&main_pool, &p, size, TX_NO_WAIT));
    return p;
}

/* Create a thread with its control block AND stack taken from the byte pool */
static TX_THREAD *spawn(const char *name, VOID (*entry)(ULONG), ULONG input,
                        ULONG stack_size, UINT prio)
{
    TX_THREAD *t = pool_alloc(sizeof(TX_THREAD));
    VOID *stack  = pool_alloc(stack_size);
    CHECK(tx_thread_create(t, (CHAR *)name, entry, input, stack, stack_size,
                           prio, prio, TX_NO_TIME_SLICE, TX_AUTO_START));
    return t;
}

/* ------------------------------------------------------------------ */
/* Software timer callback (runs in the ThreadX timer thread)          */
/* ------------------------------------------------------------------ */
static void stats_timer_cb(ULONG unused)
{
    (void)unused;
    tx_event_flags_set(&events, FLAG_STATS, TX_OR);
}

/* ------------------------------------------------------------------ */
/* Threads                                                             */
/* ------------------------------------------------------------------ */
static bool send_one(ULONG seq)
{
    msg_t *m = NULL;

    if (tx_block_allocate(&msg_pool, (VOID **)&m, TX_NO_WAIT) != TX_SUCCESS) {
        stats.dropped_pool++;
        return false;
    }

    m->seq = seq;
    m->created_tick = tx_time_get();
    for (int i = 0; i < 4; i++) {
        m->payload[i] = seq * 31u + (ULONG)i;
    }

    ULONG ptr = (ULONG)(uintptr_t)m;
    if (tx_queue_send(&msg_queue, &ptr, TX_NO_WAIT) != TX_SUCCESS) {
        tx_block_release(m);
        stats.dropped_queue++;
        return false;
    }

    stats.sent++;
    return true;
}

/* Sends one message every 100 ms, plus a burst every 50th iteration */
static void producer_entry(ULONG input)
{
    (void)input;
    wait_for_console();
    tprintf("[producer] started\n");

    ULONG seq = 0;
    for (ULONG iter = 1; ; iter++) {
        if (iter % 50 == 0) {
            tprintf("[producer] burst of %d messages\n", BURST_SIZE);
            for (int i = 0; i < BURST_SIZE; i++) {
                send_one(seq++);
            }
        } else {
            send_one(seq++);
        }
        tx_thread_sleep(MS_TO_TICKS(100));
    }
}

/* Slower than the producer, so the queue fills during bursts */
static void consumer_entry(ULONG id)
{
    wait_for_console();
    tprintf("[consumer %lu] started\n", (unsigned long)id);

    for (;;) {
        ULONG ptr;
        CHECK(tx_queue_receive(&msg_queue, &ptr, TX_WAIT_FOREVER));
        msg_t *m = (msg_t *)(uintptr_t)ptr;

        ULONG latency = tx_time_get() - m->created_tick;
        if (latency > stats.max_latency_ticks) {
            stats.max_latency_ticks = latency;      /* approximate with 2 consumers */
        }

        ULONG sum = 0;
        for (int i = 0; i < 4; i++) {
            sum += m->payload[i];
        }

        tx_thread_sleep(MS_TO_TICKS(150));          /* pretend to do work */

        if (m->seq % 10 == 0) {
            tprintf("[consumer %lu] seq=%lu sum=%lu latency=%lu ticks\n",
                    (unsigned long)id, (unsigned long)m->seq,
                    (unsigned long)sum, (unsigned long)latency);
        }

        CHECK(tx_block_release(m));
        stats.processed++;
        tx_semaphore_put(&activity_sem);            /* tell the LED thread */
    }
}

/* Toggles the LED once per processed message (counting semaphore) */
#define PICO_DEFAULT_LED_PIN 7
static void led_entry(ULONG input)
{
    (void)input;
#ifdef PICO_DEFAULT_LED_PIN
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    bool on = false;
#endif
    for (;;) {
        CHECK(tx_semaphore_get(&activity_sem, TX_WAIT_FOREVER));
#ifdef PICO_DEFAULT_LED_PIN
        on = !on;
        gpio_put(PICO_DEFAULT_LED_PIN, on);
#endif
    }
}

/* Wakes on the timer's event flag and prints kernel object state */
static void monitor_entry(ULONG input)
{
    (void)input;
    wait_for_console();

    for (;;) {
        ULONG actual;
        CHECK(tx_event_flags_get(&events, FLAG_STATS, TX_OR_CLEAR, &actual, TX_WAIT_FOREVER));

        ULONG pool_free = 0, pool_frags = 0;
        ULONG blocks_free = 0, blocks_total = 0;
        ULONG queued = 0, queue_free = 0;

        tx_byte_pool_info_get(&main_pool, NULL, &pool_free, &pool_frags, NULL, NULL, NULL);
        tx_block_pool_info_get(&msg_pool, NULL, &blocks_free, &blocks_total, NULL, NULL, NULL);
        tx_queue_info_get(&msg_queue, NULL, &queued, &queue_free, NULL, NULL, NULL);

        tprintf("\n[monitor] t=%lu ticks\n"
                "  sent=%lu processed=%lu dropped(pool)=%lu dropped(queue)=%lu\n"
                "  queue: %lu queued / %lu free | blocks: %lu free of %lu\n"
                "  byte pool: %lu bytes free, %lu fragments | max latency %lu ticks\n\n",
                (unsigned long)tx_time_get(),
                (unsigned long)stats.sent, (unsigned long)stats.processed,
                (unsigned long)stats.dropped_pool, (unsigned long)stats.dropped_queue,
                (unsigned long)queued, (unsigned long)queue_free,
                (unsigned long)blocks_free, (unsigned long)blocks_total,
                (unsigned long)pool_free, (unsigned long)pool_frags,
                (unsigned long)stats.max_latency_ticks);
    }
}


/* ------------------------------------------------------------------ */
/* Entry points                                                        */
/* ------------------------------------------------------------------ */
int main(void)
{
       gpio_init(7);
   gpio_set_dir(7, GPIO_OUT);
   gpio_put(7, 1);
    stdio_init_all();       /* needs pico_enable_stdio_usb(<target> 1) in CMake */
    tx_kernel_enter();      /* never returns */
    return 0;
}

void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;   /* deliberately unused, so it can't overlap the malloc heap */

    /* One big block from the C heap becomes ThreadX's byte pool.
       Runs before the scheduler starts, so malloc can't race with a thread. */
    void *mem = malloc(POOL_SIZE);
    if (mem == NULL) {
        for (;;) { tight_loop_contents(); }   /* heap smaller than POOL_SIZE */
    }
    CHECK(tx_byte_pool_create(&main_pool, "main pool", mem, POOL_SIZE));

    /* Synchronization objects */
    CHECK(tx_mutex_create(&print_mutex, "print", TX_INHERIT));
    CHECK(tx_semaphore_create(&activity_sem, "activity", 0));
    CHECK(tx_event_flags_create(&events, "events"));

    /* Queue storage from the byte pool; messages are one ULONG (a pointer) each */
    ULONG queue_bytes = QUEUE_DEPTH * sizeof(ULONG);
    CHECK(tx_queue_create(&msg_queue, "msg queue", TX_1_ULONG,
                          pool_alloc(queue_bytes), queue_bytes));

    /* Block pool storage: each block has a hidden pointer of overhead */
    ULONG pool_bytes = MSG_BLOCKS * (sizeof(msg_t) + sizeof(void *));
    CHECK(tx_block_pool_create(&msg_pool, "msg blocks", sizeof(msg_t),
                               pool_alloc(pool_bytes), pool_bytes));

    /* Periodic software timer, control block from the byte pool */
    stats_timer = pool_alloc(sizeof(TX_TIMER));
    CHECK(tx_timer_create(stats_timer, "stats timer", stats_timer_cb, 0,
                          MS_TO_TICKS(STATS_PERIOD_MS), MS_TO_TICKS(STATS_PERIOD_MS),
                          TX_AUTO_ACTIVATE));

    /* Threads: lower number = higher priority */
    spawn("producer",   producer_entry, 0, 3072, 4);
    spawn("consumer 1", consumer_entry, 1, 3072, 5);
    spawn("consumer 2", consumer_entry, 2, 3072, 5);
    spawn("led",        led_entry,      0, 1024, 6);
    spawn("monitor",    monitor_entry,  0, 3072, 8);
}