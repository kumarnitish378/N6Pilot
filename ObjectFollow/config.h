// SPDX-License-Identifier: GPL-3.0-or-later
// ObjectFollow build-time defaults; override with ./waf configure --define NAME=VALUE
#pragma once

#include <NP_HAL/NP_HAL_Boards.h>

#ifndef OBJECTFOLLOW_DEFAULT_MODEL
#define OBJECTFOLLOW_DEFAULT_MODEL "st_yoloxn_256"
#endif

// class to follow (model class index); -1 follows any class
#ifndef OBJECTFOLLOW_DEFAULT_CLASS
#define OBJECTFOLLOW_DEFAULT_CLASS -1
#endif

#ifndef OBJECTFOLLOW_FRAME_TIMEOUT_MS
#define OBJECTFOLLOW_FRAME_TIMEOUT_MS 100
#endif
#ifndef OBJECTFOLLOW_NPU_TIMEOUT_MS
#define OBJECTFOLLOW_NPU_TIMEOUT_MS 2000
#endif
#ifndef OBJECTFOLLOW_STATS_EVERY
#define OBJECTFOLLOW_STATS_EVERY 100
#endif

// guidance loop (telemetry thread) period and stack
#ifndef OBJECTFOLLOW_CONTROL_PERIOD_MS
#define OBJECTFOLLOW_CONTROL_PERIOD_MS 50
#endif
#ifndef OBJECTFOLLOW_TELEM_STACK
#define OBJECTFOLLOW_TELEM_STACK 8192
#endif

// a target older than this counts as lost (no fresh frame from the vision loop)
#ifndef OBJECTFOLLOW_TARGET_TIMEOUT_MS
#define OBJECTFOLLOW_TARGET_TIMEOUT_MS 500
#endif
// the autopilot counts as gone when its heartbeat is older than this
#ifndef OBJECTFOLLOW_HEARTBEAT_TIMEOUT_MS
#define OBJECTFOLLOW_HEARTBEAT_TIMEOUT_MS 3000
#endif
