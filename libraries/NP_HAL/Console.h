// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include "NP_HAL_Macros.h"
#include "Semaphores.h"

class NP_HAL::Console {
public:
    virtual void write(const uint8_t *buf, size_t len) = 0;

    void printf(const char *fmt, ...) NP_HAL_FMT_PRINTF(2, 3);
    void vprintf(const char *fmt, va_list ap);

private:
    NP_HAL::Semaphore _sem;     // one printf at a time, lines from threads do not mix
};
