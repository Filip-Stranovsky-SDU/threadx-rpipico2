# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13)

# Same platform/board/build type as the ThreadX benchmark build
set(PICO_PLATFORM "rp2350" CACHE STRING "Platform type")
set(PICO_BOARD "pico2_w" CACHE STRING "Board type")
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# Optimization level for everything (kernel, SDK, tests): -O0 -O2 -O3 -Os -Og.
# Only the -O flag varies; -g (debug info only, no code change) and -DNDEBUG stay fixed.
set(TM_OPT_LEVEL "-O3" CACHE STRING "Optimization level")
foreach(lang C CXX ASM)
    set(CMAKE_${lang}_FLAGS_RELEASE "-g ${TM_OPT_LEVEL} -DNDEBUG" CACHE STRING "" FORCE)
endforeach()

include(pico_sdk_import.cmake)

set(FREERTOS_KERNEL_PATH ${CMAKE_CURRENT_LIST_DIR}/FreeRTOS-Kernel)
include(FreeRTOS_Kernel_import.cmake)

project(pico2_freertos_app C CXX ASM)

pico_sdk_init()

execute_process(COMMAND git -C ${FREERTOS_KERNEL_PATH} rev-parse HEAD
                OUTPUT_VARIABLE FREERTOS_KERNEL_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE)

add_executable(pico2_freertos_app
    src/main.c
    src/tm_porting_layer_freertos.c
    src/tm_debug.c
    src/tm_basic_processing_test.c
    src/tm_cooperative_scheduling_test.c
    src/tm_preemptive_scheduling_test.c
    src/tm_interrupt_processing_test.c
    src/tm_interrupt_preemption_processing_test.c
    src/tm_message_processing_test.c
    src/tm_synchronization_processing_test.c
    src/tm_memory_allocation_test.c
)

target_include_directories(pico2_freertos_app PRIVATE src)
option(TM_DEBUG "Debug instrumentation (watchdog breadcrumbs)" OFF)
option(TM_PICO_INTEROP "FreeRTOS Pico SDK sync/time interop" ON)
target_compile_definitions(pico2_freertos_app PRIVATE
    FREERTOS_KERNEL_COMMIT="${FREERTOS_KERNEL_COMMIT}"
    TM_OPT_LEVEL_STRING="${TM_OPT_LEVEL}"
    TM_DEBUG=$<BOOL:${TM_DEBUG}>
    TM_PICO_INTEROP=$<BOOL:${TM_PICO_INTEROP}>)

pico_enable_stdio_uart(pico2_freertos_app 0)
pico_enable_stdio_usb(pico2_freertos_app 1)

target_link_libraries(pico2_freertos_app PRIVATE
    pico_stdlib
    FreeRTOS-Kernel-Heap4
)

pico_add_extra_outputs(pico2_freertos_app)

# Each upstream tm_main is renamed so all eight benchmarks live in one firmware
set_source_files_properties(src/tm_basic_processing_test.c PROPERTIES COMPILE_DEFINITIONS "tm_main=tm_basic_processing_main")
set_source_files_properties(src/tm_cooperative_scheduling_test.c PROPERTIES COMPILE_DEFINITIONS "tm_main=tm_cooperative_scheduling_main")
set_source_files_properties(src/tm_preemptive_scheduling_test.c PROPERTIES COMPILE_DEFINITIONS "tm_main=tm_preemptive_scheduling_main")
set_source_files_properties(src/tm_interrupt_processing_test.c PROPERTIES COMPILE_DEFINITIONS "tm_main=tm_interrupt_processing_main")
set_source_files_properties(src/tm_interrupt_preemption_processing_test.c PROPERTIES COMPILE_DEFINITIONS "tm_main=tm_interrupt_preemption_processing_main")
set_source_files_properties(src/tm_message_processing_test.c PROPERTIES COMPILE_DEFINITIONS "tm_main=tm_message_processing_main")
set_source_files_properties(src/tm_synchronization_processing_test.c PROPERTIES COMPILE_DEFINITIONS "tm_main=tm_synchronization_processing_main")
set_source_files_properties(src/tm_memory_allocation_test.c PROPERTIES COMPILE_DEFINITIONS "tm_main=tm_memory_allocation_main")
