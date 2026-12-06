// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Board selection. CONFIG_HAL_BOARD is set by the build system
  (./waf configure --board ...), the board header supplies HAL_* defaults.
 */
#pragma once

#define HAL_BOARD_SITL  3
#define HAL_BOARD_N6    21

#ifndef CONFIG_HAL_BOARD
#error "CONFIG_HAL_BOARD must be defined: run ./waf configure --board <name>"
#endif

#if CONFIG_HAL_BOARD == HAL_BOARD_SITL
#include <NP_HAL/board/sitl.h>
#elif CONFIG_HAL_BOARD == HAL_BOARD_N6
#include <NP_HAL/board/n6.h>
#else
#error "Unknown CONFIG_HAL_BOARD"
#endif

// ---- defaults a board header may override ----

#ifndef HAL_BOARD_NAME
#define HAL_BOARD_NAME "unknown"
#endif

// data cache line size; DMA / NPU buffers are aligned to it
#ifndef HAL_CACHE_LINE_SIZE
#define HAL_CACHE_LINE_SIZE 32
#endif

// memory placement of large buffers
#ifndef HAL_NPU_RAM_SECTION
#define HAL_NPU_RAM_SECTION         // NPU-local SRAM (AXISRAM3..6 on STM32N6)
#endif
#ifndef HAL_EXT_RAM_SECTION
#define HAL_EXT_RAM_SECTION         // external PSRAM (frame buffers)
#endif

#ifndef HAL_EXT_NOCACHE_SECTION
#define HAL_EXT_NOCACHE_SECTION     // external PSRAM, not cached (hardware-owned buffers)
#endif
#ifndef HAL_NOCACHE_SECTION
#define HAL_NOCACHE_SECTION         // memory DMA reads/writes without cache maintenance
#endif

#ifndef HAL_HAVE_NETWORK
#define HAL_HAVE_NETWORK 0
#endif

#ifndef HAL_GCS_ENABLED
#define HAL_GCS_ENABLED 1
#endif

#ifndef HAL_ENABLE_DRONECAN_DRIVERS
#define HAL_ENABLE_DRONECAN_DRIVERS 0
#endif
