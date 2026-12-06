// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_HAL.h"
#include <stdio.h>

void NP_HAL::Console::vprintf(const char *fmt, va_list ap)
{
    char buf[256];
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    if (n > 0) {
        WITH_SEMAPHORE(_sem);
        write(reinterpret_cast<const uint8_t *>(buf), size_t(n) < sizeof(buf) ? size_t(n) : sizeof(buf) - 1);
    }
}

void NP_HAL::Console::printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}
