// SPDX-License-Identifier: GPL-3.0-or-later
// Time and panic, implemented by each HAL (like ArduPilot's AP_HAL/system.h)
#pragma once

#include <stdint.h>
#include "NP_HAL_Macros.h"

namespace NP_HAL {
    uint32_t millis();
    uint32_t micros();
    uint64_t micros64();
    void panic(const char *fmt, ...) NP_HAL_FMT_PRINTF(1, 2) NP_HAL_NORETURN;
}
