// SPDX-License-Identifier: GPL-3.0-or-later
// Host stand-in for NP_HAL_N6.h (Tools/tests/venc_host)
#pragma once
#include <stdint.h>
#define HAL_BOARD_N6 2
#define CONFIG_HAL_BOARD HAL_BOARD_N6
#define NP_VENC_ENABLED 1
#define VENC_HOST_TEST 1
#define HAL_EXT_NOCACHE_SECTION
#define HAL_EXT_RAM_SECTION
#include <NP_HAL/NP_HAL.h>
