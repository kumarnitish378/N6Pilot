// SPDX-License-Identifier: GPL-3.0-or-later
/*
  2D graphics accelerator (DMA2D / Chrom-ART on STM32N6).
  Operations may run asynchronously: call wait() before the CPU touches dst.
 */
#pragma once

#include <stdint.h>
#include "ImageView.h"

class NP_HAL::GFX2D {
public:
    // scale (nearest) + pixel format conversion, src -> whole of dst
    virtual bool blit_scaled(const ImageView &src, ImageView &dst) = 0;
    // solid rectangle, colour as 0xRRGGBB, clipped to dst
    virtual void fill_rect(ImageView &dst, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb) = 0;
    // block until queued operations are finished
    virtual void wait() {}
};

namespace NP_HAL {

// Portable CPU implementation, used by SITL and as fallback on boards
class GFX2D_Software : public GFX2D {
public:
    bool blit_scaled(const ImageView &src, ImageView &dst) override;
    void fill_rect(ImageView &dst, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb) override;
};

}
