// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <NP_HAL/NP_HAL_Boards.h>

// frames streamed from the PC (Tools/vision/udp_sender.py)
#ifndef NP_CAMERA_UDP_ENABLED
#define NP_CAMERA_UDP_ENABLED HAL_HAVE_NETWORK
#endif

// built-in moving test pattern, works everywhere
#ifndef NP_CAMERA_TESTPATTERN_ENABLED
#define NP_CAMERA_TESTPATTERN_ENABLED 1
#endif

// MIPI CSI-2 sensor through the STM32N6 DCMIPP
#ifndef NP_CAMERA_DCMIPP_ENABLED
#if CONFIG_HAL_BOARD == HAL_BOARD_N6
#define NP_CAMERA_DCMIPP_ENABLED 1
#else
#define NP_CAMERA_DCMIPP_ENABLED 0
#endif
#endif
// display-path frame size from the DCMIPP (the board LCD)
#ifndef NP_CAMERA_DCMIPP_WIDTH
#define NP_CAMERA_DCMIPP_WIDTH 800
#define NP_CAMERA_DCMIPP_HEIGHT 480
#endif
// frames between auto-exposure updates
#ifndef NP_CAMERA_DCMIPP_AE_EVERY
#define NP_CAMERA_DCMIPP_AE_EVERY 4
#endif

#if NP_CAMERA_DCMIPP_ENABLED && CONFIG_HAL_BOARD != HAL_BOARD_N6
#error "NP_CAMERA_DCMIPP_ENABLED needs an STM32N6 board"
#endif

// largest frame a backend may deliver
#ifndef NP_CAMERA_MAX_WIDTH
#define NP_CAMERA_MAX_WIDTH 640
#endif
#ifndef NP_CAMERA_MAX_HEIGHT
#define NP_CAMERA_MAX_HEIGHT 480
#endif

#ifndef NP_CAMERA_UDP_PORT
#define NP_CAMERA_UDP_PORT 5000
#endif
