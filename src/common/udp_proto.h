/*
 * udp_proto.h - wire format shared by the firmware and tools/*.py
 *
 * All fields little-endian. Keep in sync with the struct formats in
 * tools/udp_sender.py and tools/display_viewer.py.
 *
 * Frame chunk (PC -> app on UDP_FRAME_PORT, app -> viewer on UDP_DISPLAY_PORT)
 *   off size field
 *    0   4   magic        "N6FR"
 *    4   4   frame_id     increments per frame
 *    8   2   chunk_idx    0 .. chunk_count-1
 *   10   2   chunk_count
 *   12   2   width
 *   14   2   height
 *   16   1   fmt          PIX_*
 *   17   1   reserved
 *   18   2   payload_len  bytes following the header
 *   20   4   total_len    full frame size in bytes
 *   24   ..  payload      bytes [chunk_idx*UDP_MAX_PAYLOAD, +payload_len)
 *
 * Result packet (app -> sender of the frame)
 *    0   4   magic        "N6RS"
 *    4   4   frame_id
 *    8   2   count
 *   10   2   reserved
 *   12   12*count detections: cls, score*1000, x, y, w, h (u16, source pixels)
 */
#ifndef UDP_PROTO_H
#define UDP_PROTO_H

#include <stdint.h>
#include <stddef.h>

#define UDP_FRAME_MAGIC      0x5246364Eu   /* "N6FR" */
#define UDP_RESULT_MAGIC     0x5352364Eu   /* "N6RS" */

#define UDP_FRAME_HDR_SIZE   24u
#define UDP_MAX_PAYLOAD      1400u          /* every chunk but the last is this size */
#define UDP_MAX_CHUNKS       1024u

#define UDP_RESULT_HDR_SIZE  12u
#define UDP_RESULT_DET_SIZE  12u

/* Payload formats. PIX_F32 carries a float32 tensor (width = element count, height = 1). */
enum { PIX_RGB888 = 1, PIX_RGB565 = 2, PIX_GRAY8 = 3, PIX_F32 = 4 };

static inline uint32_t udp_bytes_per_elem(uint8_t fmt)
{
    switch (fmt) {
    case PIX_RGB888: return 3u;
    case PIX_RGB565: return 2u;
    case PIX_GRAY8:  return 1u;
    case PIX_F32:    return 4u;
    default:         return 0u;
    }
}

typedef struct {
    uint32_t magic;
    uint32_t frame_id;
    uint16_t chunk_idx;
    uint16_t chunk_count;
    uint16_t width;
    uint16_t height;
    uint8_t  fmt;
    uint16_t payload_len;
    uint32_t total_len;
} udp_frame_hdr_t;

static inline void udp_wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void udp_wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static inline uint16_t udp_rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t udp_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void udp_frame_hdr_encode(uint8_t *b, const udp_frame_hdr_t *h)
{
    udp_wr32(b + 0, h->magic);
    udp_wr32(b + 4, h->frame_id);
    udp_wr16(b + 8, h->chunk_idx);
    udp_wr16(b + 10, h->chunk_count);
    udp_wr16(b + 12, h->width);
    udp_wr16(b + 14, h->height);
    b[16] = h->fmt;
    b[17] = 0;
    udp_wr16(b + 18, h->payload_len);
    udp_wr32(b + 20, h->total_len);
}

/* Returns 0 if the packet is a well-formed frame chunk. */
static inline int udp_frame_hdr_decode(const uint8_t *b, size_t n, udp_frame_hdr_t *h)
{
    if (n < UDP_FRAME_HDR_SIZE) return -1;
    h->magic = udp_rd32(b + 0);
    if (h->magic != UDP_FRAME_MAGIC) return -1;
    h->frame_id    = udp_rd32(b + 4);
    h->chunk_idx   = udp_rd16(b + 8);
    h->chunk_count = udp_rd16(b + 10);
    h->width       = udp_rd16(b + 12);
    h->height      = udp_rd16(b + 14);
    h->fmt         = b[16];
    h->payload_len = udp_rd16(b + 18);
    h->total_len   = udp_rd32(b + 20);
    if (h->chunk_count == 0 || h->chunk_idx >= h->chunk_count) return -1;
    if (h->payload_len > UDP_MAX_PAYLOAD) return -1;
    if (n < UDP_FRAME_HDR_SIZE + (size_t)h->payload_len) return -1;
    return 0;
}

#endif /* UDP_PROTO_H */
