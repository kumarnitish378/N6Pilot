// SPDX-License-Identifier: GPL-3.0-or-later
// Common macros, as in ArduPilot's AP_Common.h
#pragma once

#include <stddef.h>
#include <stdint.h>

#define ARRAY_SIZE(_arr)    (sizeof(_arr) / sizeof(_arr[0]))
#define PACKED              __attribute__((__packed__))
#define WARN_IF_UNUSED      __attribute__((warn_unused_result))
#define NOINLINE            __attribute__((noinline))
#define FMT_PRINTF(a, b)    __attribute__((format(printf, a, b)))
#define NP_ALIGNED(n)       __attribute__((aligned(n)))

// disallow copies of driver / singleton objects
#define CLASS_NO_COPY(c)                \
    c(const c &other) = delete;         \
    c &operator=(const c &) = delete

// round up to a multiple of the D-cache line, for DMA / NPU buffers
#define NP_CACHE_ALIGN_UP(n)    (((n) + HAL_CACHE_LINE_SIZE - 1) & ~size_t(HAL_CACHE_LINE_SIZE - 1))
