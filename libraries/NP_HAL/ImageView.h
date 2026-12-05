// SPDX-License-Identifier: GPL-3.0-or-later
/*
  A non-owning view of an image in memory. Used between camera, NPU input,
  2D accelerator and display so buffers are passed around, never copied.
 */
#pragma once

#include <stdint.h>

namespace NP_HAL {

enum class PixelFormat : uint8_t {
    NONE   = 0,
    RGB888 = 1,     // R,G,B bytes
    RGB565 = 2,     // little-endian 16 bit
    GRAY8  = 3,
};

static inline uint8_t bytes_per_pixel(PixelFormat f)
{
    switch (f) {
    case PixelFormat::RGB888: return 3;
    case PixelFormat::RGB565: return 2;
    case PixelFormat::GRAY8:  return 1;
    default:                  return 0;
    }
}

struct ImageView {
    uint8_t *data;
    uint16_t width;
    uint16_t height;
    uint32_t stride;        // bytes per row
    PixelFormat format;

    static ImageView make(uint8_t *buf, uint16_t w, uint16_t h, PixelFormat fmt) {
        return ImageView{buf, w, h, uint32_t(w) * bytes_per_pixel(fmt), fmt};
    }
    uint32_t size_bytes() const { return stride * height; }
    bool valid() const { return data != nullptr && width > 0 && height > 0 && format != PixelFormat::NONE; }
};

} // namespace NP_HAL
