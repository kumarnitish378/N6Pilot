// SPDX-License-Identifier: GPL-3.0-or-later
// PersonDetect build-time defaults; override with ./waf configure --define NAME=VALUE
#pragma once

#include <NP_HAL/NP_HAL_Boards.h>

// model used unless --model=<name> is given (see NP_ObjectDetect_Models.cpp)
#ifndef PERSONDETECT_DEFAULT_MODEL
#define PERSONDETECT_DEFAULT_MODEL "st_yoloxn_256"
#endif

// how long get_frame() / the NPU may block before the loop goes round again
#ifndef PERSONDETECT_FRAME_TIMEOUT_MS
#define PERSONDETECT_FRAME_TIMEOUT_MS 100
#endif
#ifndef PERSONDETECT_NPU_TIMEOUT_MS
#define PERSONDETECT_NPU_TIMEOUT_MS 2000
#endif

// print timing statistics every N frames
#ifndef PERSONDETECT_STATS_EVERY
#define PERSONDETECT_STATS_EVERY 100
#endif

// telemetry thread (MAVLink / DroneCAN): update period and stack
#ifndef PERSONDETECT_TELEM_PERIOD_MS
#define PERSONDETECT_TELEM_PERIOD_MS 20
#endif
#ifndef PERSONDETECT_TELEM_STACK
#define PERSONDETECT_TELEM_STACK 8192
#endif
