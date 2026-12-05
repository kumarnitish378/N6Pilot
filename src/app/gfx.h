/*
 * gfx.h - software drawing into an RGB565 framebuffer.
 * On the board, gfx_frame_to_rgb565() is the place to switch to DMA2D (Chrom-ART).
 */
#ifndef GFX_H
#define GFX_H

#include <stdint.h>
#include "frame_source.h"

#define GFX_RGB565(r, g, b) \
    (uint16_t)((((unsigned)(r) & 0xF8u) << 8) | (((unsigned)(g) & 0xFCu) << 3) | ((unsigned)(b) >> 3))

/* Scale a frame (any PIX_* format) to fill the framebuffer (nearest neighbour). */
void gfx_frame_to_rgb565(const frame_t *f, uint16_t *fb, int fw, int fh);

/* Rectangle outline, clipped to the framebuffer. */
void gfx_rect(uint16_t *fb, int fw, int fh, int x, int y, int w, int h, uint16_t color, int thickness);

#endif /* GFX_H */
