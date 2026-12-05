/* pipeline.c - see pipeline.h */
#include "pipeline.h"
#include "gfx.h"
#include "udp_proto.h"

int pipeline_preprocess(const frame_t *f, uint8_t *nn_in)
{
    if (f->w == 0 || f->h == 0 || frame_bytes_per_pixel(f->fmt) == 0) return -1;

    /* Nearest-neighbour stretch. On the board the camera pipeline delivers the
       NN-sized image directly and this becomes a copy (or nothing). */
    for (int y = 0; y < NN_IN_H; y++) {
        int sy = y * f->h / NN_IN_H;
        uint8_t *dst = nn_in + (size_t)y * NN_IN_W * NN_IN_C;
        for (int x = 0; x < NN_IN_W; x++) {
            int sx = x * f->w / NN_IN_W;
            frame_pixel_rgb(f, sx, sy, &dst[0], &dst[1], &dst[2]);
            dst += NN_IN_C;
        }
    }
    return 0;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* Decoder for the stub layout: out[0] = n, then n x {cls, score, cx, cy, w, h} (0..1).
   TODO: add a decoder for the real model (e.g. YOLO / SSD) and select it here. */
int pipeline_postprocess(const float *out, int n_out, const frame_t *f, results_t *r)
{
    r->frame_id = f->frame_id;
    r->src_w = f->w;
    r->src_h = f->h;
    r->count = 0;
    if (n_out < 1) return 0;

    int n = (int)out[0];
    if (n > (n_out - 1) / 6) n = (n_out - 1) / 6;

    for (int i = 0; i < n && r->count < MAX_DETECTIONS; i++) {
        const float *d = out + 1 + i * 6;
        if (d[1] < SCORE_THRESHOLD) continue;
        float x0 = clampf(d[2] - d[4] / 2, 0.0f, 1.0f), y0 = clampf(d[3] - d[5] / 2, 0.0f, 1.0f);
        float x1 = clampf(d[2] + d[4] / 2, 0.0f, 1.0f), y1 = clampf(d[3] + d[5] / 2, 0.0f, 1.0f);
        detection_t *o = &r->det[r->count++];
        o->cls = (uint16_t)d[0];
        o->score = d[1];
        o->x = x0 * f->w;
        o->y = y0 * f->h;
        o->w = (x1 - x0) * f->w;
        o->h = (y1 - y0) * f->h;
    }
    return r->count;
}

void pipeline_draw(const frame_t *f, const results_t *r, uint16_t *fb)
{
    static const uint16_t colors[] = {
        GFX_RGB565(0, 255, 0), GFX_RGB565(255, 64, 64), GFX_RGB565(64, 160, 255), GFX_RGB565(255, 220, 0),
    };
    const float sx = (float)DISPLAY_W / f->w, sy = (float)DISPLAY_H / f->h;

    gfx_frame_to_rgb565(f, fb, DISPLAY_W, DISPLAY_H);
    for (int i = 0; i < r->count; i++) {
        const detection_t *d = &r->det[i];
        gfx_rect(fb, DISPLAY_W, DISPLAY_H, (int)(d->x * sx), (int)(d->y * sy), (int)(d->w * sx),
                 (int)(d->h * sy), colors[d->cls % 4], 3);
    }
}

static uint16_t to_u16(float v) { return (uint16_t)clampf(v + 0.5f, 0.0f, 65535.0f); }

size_t pipeline_encode_results(const results_t *r, uint8_t *buf, size_t cap)
{
    int n = r->count;
    size_t need = UDP_RESULT_HDR_SIZE + (size_t)n * UDP_RESULT_DET_SIZE;
    if (cap < need) return 0;

    udp_wr32(buf + 0, UDP_RESULT_MAGIC);
    udp_wr32(buf + 4, r->frame_id);
    udp_wr16(buf + 8, (uint16_t)n);
    udp_wr16(buf + 10, 0);
    for (int i = 0; i < n; i++) {
        const detection_t *d = &r->det[i];
        uint8_t *p = buf + UDP_RESULT_HDR_SIZE + (size_t)i * UDP_RESULT_DET_SIZE;
        udp_wr16(p + 0, d->cls);
        udp_wr16(p + 2, to_u16(d->score * 1000.0f));
        udp_wr16(p + 4, to_u16(d->x));
        udp_wr16(p + 6, to_u16(d->y));
        udp_wr16(p + 8, to_u16(d->w));
        udp_wr16(p + 10, to_u16(d->h));
    }
    return need;
}
