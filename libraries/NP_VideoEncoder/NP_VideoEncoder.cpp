// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_VideoEncoder.h"

#if !NP_VENC_ENABLED

bool NP_VideoEncoder::init(const Config &cfg)
{
    _cfg = cfg;
    _ready = false;
    return false;
}

bool NP_VideoEncoder::encode(const NP_HAL::ImageView &img, uint8_t *out, size_t out_max, size_t &len,
                             bool &keyframe)
{
    (void)img;
    (void)out;
    (void)out_max;
    len = 0;
    keyframe = false;
    return false;
}

#endif
