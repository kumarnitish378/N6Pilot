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

#if NP_VENC_ENABLED && CONFIG_HAL_BOARD == HAL_BOARD_N6
#include <NP_HAL_N6/venc.h>

bool NP_VideoEncoder::init(const Config &cfg)
{
    _cfg = cfg;
    _frame = 0;
    _ready = HALN6::venc_init({cfg.width, cfg.height, cfg.fps, cfg.bitrate, cfg.gop});
    return _ready;
}

bool NP_VideoEncoder::encode(const NP_HAL::ImageView &img, uint8_t *out, size_t out_max, size_t &len,
                             bool &keyframe)
{
    len = 0;
    keyframe = false;
    if (!_ready || !HALN6::venc_encode(img, out, out_max, len, keyframe)) {
        return false;
    }
    _frame++;
    return true;
}

#elif NP_VENC_ENABLED
#error "NP_VENC_ENABLED needs the STM32N6 VENC"
#endif
