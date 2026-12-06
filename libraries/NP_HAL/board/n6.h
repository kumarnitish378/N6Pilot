// SPDX-License-Identifier: GPL-3.0-or-later
// STM32N6 boards. Board-specific values come from hwdef.dat (as -D defines).
#pragma once

#ifndef HAL_BOARD_NAME
#define HAL_BOARD_NAME          "STM32N6"
#endif

#define HAL_CACHE_LINE_SIZE     32      // Cortex-M55 D-cache line

// Sections are defined by libraries/NP_HAL_N6/hwdef/common/*.ld
#define HAL_NPU_RAM_SECTION     __attribute__((section(".npu_ram")))
#define HAL_EXT_RAM_SECTION     __attribute__((section(".ext_ram")))
// not cached (MPU region): DMA descriptors and small DMA buffers
#define HAL_NOCACHE_SECTION     __attribute__((section(".nocache")))
// not cached, in PSRAM: large buffers only hardware reads/writes (video encoder)
#define HAL_EXT_NOCACHE_SECTION __attribute__((section(".ext_nocache")))

// Ethernet + lwIP (NP_HAL_N6/eth.cpp, Network.cpp); hwdef.dat: define HAL_HAVE_NETWORK 0 to leave it out
#ifndef HAL_HAVE_NETWORK
#define HAL_HAVE_NETWORK        1
#endif
