// SPDX-License-Identifier: GPL-3.0-or-later
// Host stand-in for NP_HAL.h: only what venc.cpp uses
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <NP_HAL/ImageView.h>

namespace NP_HAL {
uint32_t millis();
struct Console { void printf(const char *fmt, ...); };
struct Scheduler { void delay_microseconds(uint32_t us); };
struct HAL { Console *console; Scheduler *scheduler; };
const HAL &get_HAL();
}
