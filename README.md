# Eclipse ThreadX RTOS on RPi Pico 2

This project should make a working version of ThreadX on RPi Pico 2 including all the initial setup needed like register configurations, interrupt vectors, hardware clock...


## Cloning the repo

After cloning the repo run this to clone the threadX as submodule, the script also has sparse checkout setup so you keep only the relevant stuff:
```
git submodule update --init threadx
cd threadx
git sparse-checkout init --cone
git sparse-checkout set common ports/cortex_m33/gnu
```
