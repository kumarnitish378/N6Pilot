/* gfx.c - see gfx.h */
#include "gfx.h"

void gfx_frame_to_rgb565(const frame_t *f, uint16_t *fb, int fw, int fh)
{
    for (int y = 0; y < fh; y++) {
        int sy = (int)((long)y * f->h / fh);
        uint16_t *row = fb + (long)y * fw;
        for (int x = 0; x < fw; x++) {
            int sx = (int)((long)x * f->w / fw);
            uint8_t r, g, b;
            frame_pixel_rgb(f, sx, sy, &r, &g, &b);
            row[x] = GFX_RGB565(r, g, b);
        }
    }
}

static void fill(uint16_t *fb, int fw, int fh, int x0, int y0, int x1, int y1, uint16_t c)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fw) x1 = fw;
    if (y1 > fh) y1 = fh;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            fb[(long)y * fw + x] = c;
}

void gfx_rect(uint16_t *fb, int fw, int fh, int x, int y, int w, int h, uint16_t color, int t)
{
    fill(fb, fw, fh, x, y, x + w, y + t, color);             /* top    */
    fill(fb, fw, fh, x, y + h - t, x + w, y + h, color);     /* bottom */
    fill(fb, fw, fh, x, y, x + t, y + h, color);             /* left   */
    fill(fb, fw, fh, x + w - t, y, x + w, y + h, color);     /* right  */
}
