// SPDX-License-Identifier: GPL-3.0-or-later
// STM32N6 hardware JPEG encoder, see libraries/NP_HAL_N6/jpeg_hw.cpp
#pragma once

#include "NP_JPEG.h"

#if NP_JPEG_HW_ENABLED

namespace NP_JPEG_HW {

bool init();
bool encode(const NP_HAL::ImageView &img, uint8_t quality, uint8_t *out, size_t out_max,
            NP_JPEG::Result &res);

}

#endif
