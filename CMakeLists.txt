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

set(PICO_PLATFORM "rp2350" CACHE STRING "Platform type")
set(PICO_BOARD "pico2_w" CACHE STRING "Board type")


include(pico_sdk_import.cmake)

project(pico2_threadx_app C CXX ASM)


# 4. Initialize the Pico SDK runtime
pico_sdk_init()

set(THREADX_ARCH "cortex_m33" CACHE STRING "")
set(THREADX_TOOLCHAIN "gnu" CACHE STRING "")
add_subdirectory(threadx)


# 7. Define your main application target
add_executable(pico2_threadx_app
    port/pico_threadx_port.c
    src/main.c
)

# 8. Enable standard outputs (optional, for debugging via USB/UART)
pico_enable_stdio_uart(pico2_threadx_app 0)
pico_enable_stdio_usb(pico2_threadx_app 1)

target_compile_definitions(threadx PRIVATE
    SVC_Handler=isr_svcall
    PendSV_Handler=isr_pendsv
)
target_compile_definitions(threadx PUBLIC TX_SINGLE_MODE_SECURE)

target_link_options(pico2_threadx_app PRIVATE
    -Wl,--section-start=.gnu.sgstubs=0x101F0000
)


# 9. Link Pico SDK libraries and ThreadX together
target_link_libraries(pico2_threadx_app PRIVATE
    pico_stdlib
    threadx
)

# 10. Generate UF2, MAP, and bin outputs
pico_add_extra_outputs(pico2_threadx_app)