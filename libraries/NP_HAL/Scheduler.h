// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>

class NP_HAL::Scheduler {
public:
    virtual void delay(uint32_t ms) = 0;
    virtual void delay_microseconds(uint32_t us) = 0;
};
