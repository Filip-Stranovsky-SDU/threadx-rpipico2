#include <stdio.h>
#include "pico/stdlib.h"
#include "tx_api.h"


#define THREAD_STACK_SIZE 4096
TX_THREAD app_thread;
static ULONG app_thread_stack[THREAD_STACK_SIZE / sizeof(ULONG)]
    __attribute__((aligned(8)));

void app_thread_entry(ULONG thread_input);

int main() {
    // Sets up USB serial (needs pico_enable_stdio_usb in CMake)
    stdio_init_all();

    // Initializes ThreadX and never returns
    tx_kernel_enter();

    return 0;
}

void tx_application_define(void *first_unused_memory) {
    (void)first_unused_memory;

    tx_thread_create(&app_thread,
                     "Application Thread",
                     app_thread_entry,
                     0,
                     app_thread_stack,
                     sizeof(app_thread_stack),
                     1,
                     1,
                     TX_NO_TIME_SLICE,
                     TX_AUTO_START);
}

void app_thread_entry(ULONG thread_input) {
    (void)thread_input;

    // Wait for a serial terminal to attach so the first lines aren't lost
    while (!stdio_usb_connected()) {
        tx_thread_sleep(10);
    }

    printf("ThreadX is running on the RP2350\n");

    unsigned count = 0;
    while (1) {
        printf("[app_thread] count=%u, ThreadX ticks=%lu\n",
               count++, (unsigned long)tx_time_get());

        // 1 second, expressed in ThreadX ticks
        tx_thread_sleep(TX_TIMER_TICKS_PER_SECOND);
    }
}