# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion RISCV_PICO_2_3_1_0)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13)

set(TX_CORE "riscv")

if(TX_CORE STREQUAL "m33")
    set(PICO_PLATFORM "rp2350" CACHE STRING "Platform type" FORCE)
    set(THREADX_ARCH  "cortex_m33" CACHE STRING "" FORCE)
    set(TX_PORT_FILE  port/pico_threadx_port_m33.c)
elseif(TX_CORE STREQUAL "riscv")
    set(PICO_PLATFORM "rp2350-riscv" CACHE STRING "Platform type" FORCE)
    set(THREADX_ARCH  "risc-v32" CACHE STRING "" FORCE)
    set(TX_PORT_FILE  
        port/pico_threadx_port_riscv.c
        port/trap_entry.S
    )
    
else()
    message(FATAL_ERROR "TX_CORE must be 'm33' or 'riscv', got '${TX_CORE}'")
endif()

set(PICO_BOARD pico2_w CACHE STRING "Board type")

include(pico_sdk_import.cmake)

project(pico2_threadx_app C CXX ASM)


pico_sdk_init()

set(THREADX_TOOLCHAIN "gnu" CACHE STRING "")
add_subdirectory(threadx)


# ---- ThreadX settings ----
if(TX_CORE STREQUAL "m33")
    target_compile_definitions(threadx PRIVATE
        SVC_Handler=isr_svcall
        PendSV_Handler=isr_pendsv
    )
    target_compile_definitions(threadx PUBLIC TX_SINGLE_MODE_SECURE TX_CORE_M33=1)
else()
    target_compile_definitions(threadx PUBLIC TX_CORE_RISCV=1)
endif()

add_subdirectory(src)