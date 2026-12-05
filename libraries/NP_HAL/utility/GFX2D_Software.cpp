// SPDX-License-Identifier: GPL-3.0-or-later
#include <NP_HAL/NP_HAL.h>

using namespace NP_HAL;

static inline void read_rgb(const uint8_t *p, PixelFormat f, uint8_t &r, uint8_t &g, uint8_t &b)
{
    switch (f) {
    case PixelFormat::RGB888:
        r = p[0]; g = p[1]; b = p[2];
        break;
    case PixelFormat::RGB565: {
        const uint16_t v = uint16_t(p[0] | (p[1] << 8));
        r = uint8_t(((v >> 11) & 0x1F) << 3);
        g = uint8_t(((v >> 5) & 0x3F) << 2);
        b = uint8_t((v & 0x1F) << 3);
        break;
    }
    default:
        r = g = b = p[0];
        break;
    }
}

static inline void write_rgb(uint8_t *p, PixelFormat f, uint8_t r, uint8_t g, uint8_t b)
{
    switch (f) {
    case PixelFormat::RGB888:
        p[0] = r; p[1] = g; p[2] = b;
        break;
    case PixelFormat::RGB565: {
        const uint16_t v = uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
        p[0] = uint8_t(v);
        p[1] = uint8_t(v >> 8);
        break;
    }
    default:
        p[0] = uint8_t((r * 77 + g * 150 + b * 29) >> 8);
        break;
    }
}

bool GFX2D_Software::blit_scaled(const ImageView &src, ImageView &dst)
{
    if (!src.valid() || !dst.valid()) {
        return false;
    }
    const uint8_t sbpp = bytes_per_pixel(src.format);
    const uint8_t dbpp = bytes_per_pixel(dst.format);

    // fixed-point source step (16.16), no division in the inner loop
    const uint32_t step_x = (uint32_t(src.width) << 16) / dst.width;
    const uint32_t step_y = (uint32_t(src.height) << 16) / dst.height;

    const bool same_format = src.format == dst.format;
    uint32_t fy = 0;
    for (uint16_t y = 0; y < dst.height; y++, fy += step_y) {
        const uint8_t *srow = src.data + (fy >> 16) * src.stride;
        uint8_t *drow = dst.data + y * dst.stride;
        uint32_t fx = 0;
        for (uint16_t x = 0; x < dst.width; x++, fx += step_x) {
            const uint8_t *sp = srow + (fx >> 16) * sbpp;
            uint8_t *dp = drow + x * dbpp;
            if (same_format) {
                for (uint8_t i = 0; i < sbpp; i++) {
                    dp[i] = sp[i];
                }
            } else {
                uint8_t r, g, b;
                read_rgb(sp, src.format, r, g, b);
                write_rgb(dp, dst.format, r, g, b);
            }
        }
    }
    return true;
}

void GFX2D_Software::fill_rect(ImageView &dst, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb)
{
    int32_t x0 = x < 0 ? 0 : x;
    int32_t y0 = y < 0 ? 0 : y;
    int32_t x1 = x + w > dst.width ? dst.width : x + w;
    int32_t y1 = y + h > dst.height ? dst.height : y + h;
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    const uint8_t bpp = bytes_per_pixel(dst.format);
    uint8_t px[3];
    write_rgb(px, dst.format, uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb));
    for (int32_t yy = y0; yy < y1; yy++) {
        uint8_t *p = dst.data + yy * dst.stride + x0 * bpp;
        for (int32_t xx = x0; xx < x1; xx++, p += bpp) {
            for (uint8_t i = 0; i < bpp; i++) {
                p[i] = px[i];
            }
        }
    }
}
