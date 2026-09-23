# Eclipse ThreadX RTOS on RPi Pico 2

This project should make a working version of ThreadX on RPi Pico 2 including all the initial setup needed like register configurations, interrupt vectors, hardware clock...


## Cloning the repo

After cloning the repo run this to clone the threadX as submodule, the script also has sparse checkout setup so you keep only the relevant stuff:
```
git submodule update --init threadx
cd threadx
git sparse-checkout init --cone
git sparse-checkout set common ports/cortex_m33/gnu utility
```

## Running
I have the *Raspberry Pi Pico* extension with bunch of other stuff, *Serial Monitor* for text output, I did get the cmake configured, let's see if it is portable. It should print on loop into the Serial Monitor on some port **GLHF**
