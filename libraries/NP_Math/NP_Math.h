// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <math.h>
#include <stdint.h>

template <typename T>
static inline T constrain_value(const T amt, const T low, const T high)
{
    return amt < low ? low : (amt > high ? high : amt);
}

#ifndef MIN
template <typename T>
static inline T MIN(const T a, const T b) { return a < b ? a : b; }
#endif
#ifndef MAX
template <typename T>
static inline T MAX(const T a, const T b) { return a > b ? a : b; }
#endif

static inline float constrain_float(float amt, float low, float high)
{
    return constrain_value(amt, low, high);
}

static inline float sigmoidf_np(float x)
{
    return 1.0f / (1.0f + expf(-x));
}

// inverse of the sigmoid: the logit whose sigmoid equals p (0 < p < 1)
static inline float logitf_np(float p)
{
    return -logf(1.0f / p - 1.0f);
}
