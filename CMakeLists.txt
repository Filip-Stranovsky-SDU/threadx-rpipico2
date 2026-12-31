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
cmake_minimum_required(VERSION 3.18)

set(RTOS_CORE "riscv")   # "m33" or "riscv"

if(RTOS_CORE STREQUAL "m33")
    set(PICO_PLATFORM "rp2350" CACHE STRING "Platform type" FORCE)
    set(FREERTOS_PORT RP2350_ARM_NTZ)
elseif(RTOS_CORE STREQUAL "riscv")
    set(PICO_PLATFORM "rp2350-riscv" CACHE STRING "Platform type" FORCE)
    set(FREERTOS_PORT RP2350_RISC-V)
else()
    message(FATAL_ERROR "RTOS_CORE must be 'm33' or 'riscv', got '${RTOS_CORE}'")
endif()

set(PICO_BOARD pico2_w CACHE STRING "Board type")

include(pico_sdk_import.cmake)

project(pico2_freertos_app C CXX ASM)

pico_sdk_init()

# ---- FreeRTOS kernel ----
# Use -DFREERTOS_KERNEL_PATH=... (or the environment variable) for a local copy.
# Otherwise the kernel is downloaded into build/_deps.
if(NOT FREERTOS_KERNEL_PATH AND DEFINED ENV{FREERTOS_KERNEL_PATH})
    set(FREERTOS_KERNEL_PATH $ENV{FREERTOS_KERNEL_PATH})
endif()
if(NOT FREERTOS_KERNEL_PATH)
    # Pin FREERTOS_TAG to a full commit hash before recording results
    set(FREERTOS_TAG 4f7299d6ea746b27a9dd19e87af568e34bd65b15 CACHE STRING "FreeRTOS kernel commit or tag")
    include(FetchContent)
    FetchContent_Declare(freertos_kernel
        GIT_REPOSITORY https://github.com/raspberrypi/FreeRTOS-Kernel.git
        GIT_TAG        ${FREERTOS_TAG}
        SOURCE_SUBDIR  none   # download only; the port is included below
    )
    FetchContent_MakeAvailable(freertos_kernel)
    set(FREERTOS_KERNEL_PATH ${freertos_kernel_SOURCE_DIR})
    set(freertos_downloaded TRUE)
endif()

# Hazard3 tick handler fix (Community-Supported-Ports PR #39, not yet merged)
if(RTOS_CORE STREQUAL "riscv")
    find_package(Git REQUIRED)
    set(patch ${CMAKE_SOURCE_DIR}/patches/rp2350-riscv-tick.patch)
    set(git ${GIT_EXECUTABLE} -C ${FREERTOS_KERNEL_PATH} apply --ignore-whitespace
        --directory=portable/ThirdParty)
    # Succeeds only if the patch is already applied
    execute_process(COMMAND ${git} --reverse --check ${patch}
        RESULT_VARIABLE not_applied OUTPUT_QUIET ERROR_QUIET)
    if(not_applied)
        if(NOT freertos_downloaded)
            message(FATAL_ERROR "Apply ${patch} to ${FREERTOS_KERNEL_PATH} first")
        endif()
        execute_process(COMMAND ${git} ${patch} RESULT_VARIABLE failed)
        if(failed)
            message(FATAL_ERROR "Could not apply ${patch}; is the fix already upstream?")
        endif()
    endif()
endif()

# The RP2350 ports live in one of two places, depending on the kernel checkout
set(port_found FALSE)
foreach(base portable/ThirdParty/GCC portable/ThirdParty/Community-Supported-Ports/GCC)
    set(import ${FREERTOS_KERNEL_PATH}/${base}/${FREERTOS_PORT}/FreeRTOS_Kernel_import.cmake)
    if(EXISTS ${import})
        include(${import})
        set(port_found TRUE)
        break()
    endif()
endforeach()
if(NOT port_found)
    message(FATAL_ERROR "${FREERTOS_PORT} port not found. Run: git submodule update --init (inside FreeRTOS-Kernel)")
endif()

add_subdirectory(src)