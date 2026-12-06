// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_HAL_SITL.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_SITL

#include <chrono>
#include <thread>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

using namespace HALSITL;

static const auto start_time = std::chrono::steady_clock::now();

uint64_t NP_HAL::micros64()
{
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - start_time).count());
}

uint32_t NP_HAL::micros()
{
    return uint32_t(micros64());
}

uint32_t NP_HAL::millis()
{
    return uint32_t(micros64() / 1000U);
}

void NP_HAL::panic(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fputs("PANIC: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    exit(1);
}

void Scheduler::delay(uint32_t ms)
{
    if (ms == 0) {
        std::this_thread::yield();
        return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

void Scheduler::delay_microseconds(uint32_t us)
{
    std::this_thread::sleep_for(std::chrono::microseconds(us));
}

#endif
