# STM32H743 qualification firmware

Bare-metal, FreeRTOS, ThreadX, and Zephyr images for the physical qualification of the headers in `include/ouroboros/`. The library does not program DMA and does not emit cache-maintenance instructions. This firmware does.

`./tools/build.sh all` does not build or flash these images. The measured elf checksums are in `docs/QUALIFICATION.md` and `docs/ENDURANCE.md`. Rebuilding here does not replace those measurements.

The accepted endurance log is `qualification/evidence/h743/endurance-uart.log`. The rejected one-minute image is `qualification/evidence/h743/endurance-uart-starved.log`.
