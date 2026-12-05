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

#ifndef HAL_HAVE_NETWORK
#define HAL_HAVE_NETWORK        0       // TODO: Ethernet driver
#endif
