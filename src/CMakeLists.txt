set(TM_DIR ${CMAKE_SOURCE_DIR}/threadx/utility/benchmarks/thread_metric
    CACHE PATH "Thread-Metric sources (use the same ones as the ThreadX build)")
set(TM_TEST_DURATION 30 CACHE STRING "Seconds per reporting period")
option(TM_DEBUG "Enable debug tick hook" OFF)
set(TM_OPT_LEVEL O2 CACHE STRING "Optimization level: O0 O2 O3 Os Og")
set(TM_TEST_OPT_LEVEL O0 CACHE STRING "Level for everything except the kernel")


# Names must match main.c: tm_<name>_main, upstream file tm_<name>_test.c
set(TM_TESTS
    basic_processing
    cooperative_scheduling
    preemptive_scheduling
    interrupt_processing
    interrupt_preemption_processing
    message_processing
    synchronization_processing
    memory_allocation
)

set(TM_SOURCES ${CMAKE_CURRENT_LIST_DIR}/tm_porting_layer_freertos.c)
foreach(name IN LISTS TM_TESTS)
    set(file ${TM_DIR}/tm_${name}_test.c)
    list(APPEND TM_SOURCES ${file})
    set_source_files_properties(${file} PROPERTIES
        COMPILE_DEFINITIONS tm_main=tm_${name}_main
        COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/tm_porting_layer.h"
    )
endforeach()

execute_process(
    COMMAND git -C ${FREERTOS_KERNEL_PATH} rev-parse --short HEAD
    OUTPUT_VARIABLE FREERTOS_COMMIT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(NOT FREERTOS_COMMIT)
    set(FREERTOS_COMMIT unknown)
endif()

add_executable(pico2_freertos_app
    main.c
    tm_debug.c
    ${TM_SOURCES}
)
# Tests never get optimized away
target_compile_options(pico2_freertos_app PRIVATE -${TM_TEST_OPT_LEVEL})

# Only kernel gets optimization flags
file(TO_CMAKE_PATH "${FREERTOS_KERNEL_PATH}" KERNEL_DIR)
file(GLOB_RECURSE KERNEL_SOURCES ${KERNEL_DIR}/*.c ${KERNEL_DIR}/*.S)

set_property(SOURCE ${KERNEL_SOURCES} APPEND PROPERTY COMPILE_OPTIONS -${TM_OPT_LEVEL})
# src/ holds FreeRTOSConfig.h and the porting headers
target_include_directories(pico2_freertos_app PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${TM_DIR}
)

set_property(SOURCE ${CMAKE_CURRENT_LIST_DIR}/tm_porting_layer_freertos.c
    APPEND PROPERTY COMPILE_OPTIONS -${TM_OPT_LEVEL})
    
target_compile_definitions(pico2_freertos_app PRIVATE
    TM_TEST_DURATION=${TM_TEST_DURATION}
    TM_PICO_INTEROP=0
    FREERTOS_KERNEL_COMMIT="${FREERTOS_COMMIT}"
    TM_OPT_LEVEL_STRING="${TM_OPT_LEVEL}"
)
if(TM_DEBUG)
    target_compile_definitions(pico2_freertos_app PRIVATE TM_DEBUG=1)
endif()

target_link_libraries(pico2_freertos_app PRIVATE
    pico_stdlib
    hardware_irq
    hardware_timer
    hardware_clocks
    hardware_watchdog
    FreeRTOS-Kernel
    FreeRTOS-Kernel-Heap4
)

pico_enable_stdio_uart(pico2_freertos_app 1)
pico_enable_stdio_usb(pico2_freertos_app 0)

# keep the .uf2/.elf in build/, where the VS Code extension looks
set_target_properties(pico2_freertos_app PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

pico_add_extra_outputs(pico2_freertos_app)