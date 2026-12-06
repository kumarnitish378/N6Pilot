// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <NP_HAL/NP_HAL_Boards.h>

// framebuffer streamed to Tools/vision/display_viewer.py
#ifndef NP_DISPLAY_UDP_ENABLED
#define NP_DISPLAY_UDP_ENABLED HAL_HAVE_NETWORK
#endif

// STM32N6570-DK 800x480 LCD via LTDC
#ifndef NP_DISPLAY_LTDC_ENABLED
#if CONFIG_HAL_BOARD == HAL_BOARD_N6
#define NP_DISPLAY_LTDC_ENABLED 1
#else
#define NP_DISPLAY_LTDC_ENABLED 0
#endif
#endif

#if NP_DISPLAY_LTDC_ENABLED && CONFIG_HAL_BOARD != HAL_BOARD_N6
#error "NP_DISPLAY_LTDC_ENABLED needs an STM32N6 board"
#endif

#ifndef NP_DISPLAY_WIDTH
#define NP_DISPLAY_WIDTH 800
#endif
#ifndef NP_DISPLAY_HEIGHT
#define NP_DISPLAY_HEIGHT 480
#endif

#ifndef NP_DISPLAY_UDP_HOST
#define NP_DISPLAY_UDP_HOST "127.0.0.1"
#endif
#ifndef NP_DISPLAY_UDP_PORT
#define NP_DISPLAY_UDP_PORT 5001
#endif
