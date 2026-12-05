/*
 * frame_source.h - one interface for every input: camera (board) or UDP.
 * Exactly one implementation is compiled, chosen by FRAME_SOURCE.
 */
#ifndef FRAME_SOURCE_H
#define FRAME_SOURCE_H

#include <stdint.h>
#include <stddef.h>
#include "app_config.h"
#include "udp_proto.h"   /* PIX_* formats */

typedef struct {
    uint8_t *data;
    uint16_t w, h;
    uint8_t  fmt;        /* PIX_RGB888, PIX_RGB565 or PIX_GRAY8 */
    uint32_t size;       /* bytes */
    uint32_t frame_id;
} frame_t;

int      frame_source_init(void);
/* 0 = frame ready, 1 = timeout, <0 = error. Call frame_source_release() after use. */
int      frame_source_get(frame_t *f, uint32_t timeout_ms);
void     frame_source_release(frame_t *f);
uint32_t frame_source_dropped(void);     /* incomplete/lost frames so far */
const char *frame_source_name(void);

#if FRAME_SOURCE == FRAME_SRC_UDP
/* Send a packet back to whoever sent the last complete frame (used for results). */
int frame_source_udp_reply(const void *buf, size_t len);
#endif

/* Read one pixel as RGB888, whatever the frame format. */
static inline void frame_pixel_rgb(const frame_t *f, int x, int y, uint8_t *r, uint8_t *g, uint8_t *b)
{
    size_t i = (size_t)y * f->w + (size_t)x;
    switch (f->fmt) {
    case PIX_RGB888: {
        const uint8_t *p = f->data + i * 3;
        *r = p[0]; *g = p[1]; *b = p[2];
        break;
    }
    case PIX_RGB565: {
        uint16_t v = (uint16_t)(f->data[i * 2] | (f->data[i * 2 + 1] << 8));
        *r = (uint8_t)(((v >> 11) & 0x1F) << 3);
        *g = (uint8_t)(((v >> 5) & 0x3F) << 2);
        *b = (uint8_t)((v & 0x1F) << 3);
        break;
    }
    default: /* PIX_GRAY8 */
        *r = *g = *b = f->data[i];
        break;
    }
}

static inline uint32_t frame_bytes_per_pixel(uint8_t fmt)
{
    return fmt == PIX_RGB888 ? 3u : fmt == PIX_RGB565 ? 2u : fmt == PIX_GRAY8 ? 1u : 0u;
}

#endif /* FRAME_SOURCE_H */
