/* udp_chunk.c - see udp_chunk.h */
#include "udp_chunk.h"
#include <string.h>

#define STALE_WINDOW 16u   /* ids this far behind the newest are late packets */

int udp_send_chunked(int sock, const net_addr_t *dst, uint32_t frame_id,
                     uint16_t w, uint16_t h, uint8_t fmt,
                     const uint8_t *data, uint32_t total)
{
    static uint8_t pkt[UDP_FRAME_HDR_SIZE + UDP_MAX_PAYLOAD];
    udp_frame_hdr_t hdr;
    uint32_t count = (total + UDP_MAX_PAYLOAD - 1u) / UDP_MAX_PAYLOAD;

    if (count == 0 || count > UDP_MAX_CHUNKS) return -1;
    hdr.magic = UDP_FRAME_MAGIC;
    hdr.frame_id = frame_id;
    hdr.chunk_count = (uint16_t)count;
    hdr.width = w;
    hdr.height = h;
    hdr.fmt = fmt;
    hdr.total_len = total;

    for (uint32_t i = 0; i < count; i++) {
        uint32_t off = i * UDP_MAX_PAYLOAD;
        uint32_t len = total - off < UDP_MAX_PAYLOAD ? total - off : UDP_MAX_PAYLOAD;
        hdr.chunk_idx = (uint16_t)i;
        hdr.payload_len = (uint16_t)len;
        udp_frame_hdr_encode(pkt, &hdr);
        memcpy(pkt + UDP_FRAME_HDR_SIZE, data + off, len);
        if (net_udp_send(sock, pkt, UDP_FRAME_HDR_SIZE + len, dst) < 0) return -1;
    }
    return 0;
}

void udp_reasm_init(udp_reasm_t *r, uint8_t *buf, uint32_t cap)
{
    memset(r, 0, sizeof *r);
    r->buf = buf;
    r->cap = cap;
}

static int is_stale(const udp_reasm_t *r, uint32_t id)
{
    if (r->active && (uint32_t)(r->cur_id - id) - 1u < STALE_WINDOW) return 1;  /* older than current */
    if (r->any_done && (uint32_t)(r->done_id - id) < STALE_WINDOW) return 1;    /* done or older */
    return 0;
}

int udp_reasm_feed(udp_reasm_t *r, const uint8_t *pkt, size_t n, const net_addr_t *from)
{
    udp_frame_hdr_t h;
    if (udp_frame_hdr_decode(pkt, n, &h) != 0) return 0;

    uint32_t bpe = udp_bytes_per_elem(h.fmt);
    if (bpe == 0 || h.total_len > r->cap || h.chunk_count > UDP_MAX_CHUNKS) return 0;
    if (h.total_len != (uint32_t)h.width * h.height * bpe) return 0;
    uint32_t off = (uint32_t)h.chunk_idx * UDP_MAX_PAYLOAD;
    if (off + h.payload_len > h.total_len) return 0;

    if (!r->active || h.frame_id != r->cur_id) {
        if (is_stale(r, h.frame_id)) return 0;
        if (r->active && r->have < r->count) r->dropped++;
        memset(r->got, 0, sizeof r->got);
        r->active = 1;
        r->cur_id = h.frame_id;
        r->count = h.chunk_count;
        r->have = 0;
        r->cur_w = h.width;
        r->cur_h = h.height;
        r->cur_fmt = h.fmt;
        r->cur_total = h.total_len;
        if (from) r->cur_peer = *from;
    }

    uint8_t bit = (uint8_t)(1u << (h.chunk_idx & 7u));
    if (r->got[h.chunk_idx >> 3] & bit) return 0;   /* duplicate */
    r->got[h.chunk_idx >> 3] |= bit;
    memcpy(r->buf + off, pkt + UDP_FRAME_HDR_SIZE, h.payload_len);
    r->have++;

    if (r->have < r->count) return 0;

    r->active = 0;
    r->any_done = 1;
    r->done_id = r->cur_id;
    r->w = r->cur_w;
    r->h = r->cur_h;
    r->fmt = r->cur_fmt;
    r->total = r->cur_total;
    r->peer = r->cur_peer;
    return 1;
}
