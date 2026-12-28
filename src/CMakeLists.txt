set(TM_DIR ${CMAKE_SOURCE_DIR}/threadx/utility/benchmarks/thread_metric)
set(TM_TEST_DURATION 30 CACHE STRING "Seconds per reporting period")
set(TM_CYCLES 1 CACHE STRING "Reporting periods per test")

# name used in main.c  ->  upstream file
set(TM_TESTS
    basic:tm_basic_processing_test.c
    cooperative:tm_cooperative_scheduling_test.c
    preemptive:tm_preemptive_scheduling_test.c
    interrupt:tm_interrupt_processing_test.c
    interrupt_preemption:tm_interrupt_preemption_processing_test.c
    message:tm_message_processing_test.c
    synchronization:tm_synchronization_processing_test.c
    memory:tm_memory_allocation_test.c
)

set(TM_SOURCES ${TM_DIR}/threadx_example/tm_porting_layer_threadx.c)
foreach(entry IN LISTS TM_TESTS)
    string(REPLACE ":" ";" pair ${entry})
    list(GET pair 0 name)
    list(GET pair 1 file)
    list(APPEND TM_SOURCES ${TM_DIR}/${file})
    set_source_files_properties(${TM_DIR}/${file} PROPERTIES
        COMPILE_DEFINITIONS tm_main=tm_main_${name}
        COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/tm_porting_layer_pico.h"
    )
endforeach()

# TX_PORT_FILE is relative to the project root
list(TRANSFORM TX_PORT_FILE PREPEND ${CMAKE_SOURCE_DIR}/)

add_executable(pico2_threadx_app
    main.c
    ${TM_SOURCES}
    ${TX_PORT_FILE}
)

target_include_directories(pico2_threadx_app PRIVATE ${TM_DIR})

target_compile_definitions(pico2_threadx_app PRIVATE
    TM_TEST_DURATION=${TM_TEST_DURATION}
    TM_CYCLES=${TM_CYCLES}
)

target_link_libraries(pico2_threadx_app PRIVATE
    pico_stdlib
    hardware_irq
    hardware_timer
    hardware_clocks
    hardware_watchdog
    threadx
)

if(TX_CORE STREQUAL "m33")
    target_link_options(pico2_threadx_app PRIVATE
        -Wl,--section-start=.gnu.sgstubs=0x101F0000
    )
else()
    target_link_libraries(pico2_threadx_app PRIVATE hardware_riscv_platform_timer)
endif()

pico_enable_stdio_uart(pico2_threadx_app 1)
pico_enable_stdio_usb(pico2_threadx_app 0)

# keep the .uf2/.elf in build/, where the VS Code extension looks
set_target_properties(pico2_threadx_app PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

pico_add_extra_outputs(pico2_threadx_app)