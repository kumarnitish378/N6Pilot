/*
 * udp_chunk.h - send a buffer as UDP chunks, and reassemble chunks into a buffer.
 * Used for camera frames (in), the display framebuffer (out) and NN tensors
 * exchanged with tools/nn_server.py. Wire format: udp_proto.h.
 */
#ifndef UDP_CHUNK_H
#define UDP_CHUNK_H

#include <stdint.h>
#include <stddef.h>
#include "net_udp.h"
#include "udp_proto.h"

/* Send `total` bytes as one frame. Returns 0 on success. */
int udp_send_chunked(int sock, const net_addr_t *dst, uint32_t frame_id,
                     uint16_t w, uint16_t h, uint8_t fmt,
                     const uint8_t *data, uint32_t total);

typedef struct {
    /* configuration */
    uint8_t   *buf;
    uint32_t   cap;
    /* completed frame - valid after udp_reasm_feed() returns 1 */
    uint32_t   done_id;
    uint16_t   w, h;
    uint8_t    fmt;
    uint32_t   total;
    net_addr_t peer;
    /* statistics */
    uint32_t   dropped;       /* frames abandoned with chunks missing */
    /* internal state */
    uint8_t    got[UDP_MAX_CHUNKS / 8];
    int        active, any_done;
    uint32_t   cur_id;
    uint16_t   count, have;
    uint16_t   cur_w, cur_h;
    uint8_t    cur_fmt;
    uint32_t   cur_total;
    net_addr_t cur_peer;
} udp_reasm_t;

void udp_reasm_init(udp_reasm_t *r, uint8_t *buf, uint32_t cap);

/* Feed one received datagram. Returns 1 when it completed a frame, else 0.
   A frame with any chunk missing is dropped when the next frame starts. */
int udp_reasm_feed(udp_reasm_t *r, const uint8_t *pkt, size_t n, const net_addr_t *from);

#endif /* UDP_CHUNK_H */
