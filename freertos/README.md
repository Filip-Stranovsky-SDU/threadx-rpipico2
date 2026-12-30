# Thread-Metric benchmarks: FreeRTOS on Raspberry Pi Pico 2

FreeRTOS counterpart of the ThreadX Thread-Metric build. The eight Thread-Metric
test bodies and `tm_api.h` are identical to the ThreadX build; only the porting
layer, `tm_porting_layer.h`, `main.c` and the kernel differ.

## Setup

    git submodule update --init freertos/FreeRTOS-Kernel
    git -C freertos/FreeRTOS-Kernel apply ../patches/rp2350-riscv-tick-switch-fix.patch

`FreeRTOS-Kernel` is the Raspberry Pi fork, pinned to the commit used for the
measurements. The patch fixes the RP2350 RISC-V port's tick interrupt handler
(the result of `xTaskIncrementTick()` was overwritten before being tested, so a
task unblocked by the tick was never switched in). It is required for Hazard3
builds; the Cortex-M33 port is unaffected.

## Build

Pico SDK 2.3.1, board `pico2_w`, Release.

    cd freertos
    # Cortex-M33 (arm-none-eabi-gcc)
    cmake -S . -B build -G Ninja -DPICO_SDK_PATH=<path to pico-sdk>
    # or Hazard3 (RISC-V toolchain on PATH)
    cmake -S . -B build -G Ninja -DPICO_SDK_PATH=<path to pico-sdk> -DPICO_PLATFORM=rp2350-riscv
    cmake --build build

Options: `-DTM_OPT_LEVEL=-O0|-O2|-O3|-Os|-Og` (default `-O3`),
`-DTM_PICO_INTEROP=OFF` to disable the Pico SDK sync/time interop,
`-DTM_DEBUG=ON` for watchdog-scratch debug breadcrumbs.

## Run

    python3 run_benchmarks.py [--samples N] [--restore-only]

Requirements: a `picotool` executable at `tools/picotool` (not included; build it
or copy it from your Pico SDK installation), USB access to the board, and the
board's USB serial at `/dev/ttyACM0`.

The script backs up the board's flash to `original-flash.bin`, loads
`build/pico2_freertos_app.uf2`, runs all eight benchmarks (N x 30 s samples each,
default 3, fresh boot between benchmarks), writes `results.log` and `summary.csv`,
then restores the original flash. These output files are git-ignored.

## Notes

- Priorities: Thread-Metric 1 (high)..31 map to FreeRTOS `32 - p`.
- The test interrupt is raised through a spare NVIC IRQ (M33) or the Hazard3
  MEIFA CSR, because FreeRTOS itself uses SVC.
- FreeRTOS has no fixed-size block pool, so the memory allocation test measures
  heap_4 (`pvPortMalloc`/`vPortFree`); it is not a like-for-like comparison.
