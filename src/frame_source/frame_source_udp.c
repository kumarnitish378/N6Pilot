/*
 * frame_source_udp.c - receives frames as UDP chunks (see udp_proto.h) and
 * reassembles them. A frame with any missing chunk is dropped, never waited for.
 * Works unchanged on the board once net_udp.h is implemented there.
 */
#include "frame_source.h"

#if FRAME_SOURCE == FRAME_SRC_UDP

#include <string.h>
#include "net_udp.h"

#define STALE_WINDOW 16u   /* ids this far behind the newest are late packets */

static int        s_sock = -1;
static uint8_t    s_rx[UDP_FRAME_HDR_SIZE + UDP_MAX_PAYLOAD];
static uint8_t    s_frame[FRAME_MAX_BYTES];
static uint8_t    s_got[UDP_MAX_CHUNKS / 8];

static int        s_active;          /* a frame is being assembled */
static uint32_t   s_cur_id;
static uint32_t   s_last_done;
static int        s_any_done;
static uint16_t   s_count, s_have, s_w, s_h;
static uint8_t    s_fmt;
static uint32_t   s_total;
static uint32_t   s_dropped;
static net_addr_t s_peer, s_cur_peer;
static int        s_have_peer;

int frame_source_init(void)
{
    s_sock = net_udp_open(UDP_FRAME_PORT);
    return s_sock < 0 ? -1 : 0;
}

const char *frame_source_name(void) { return "UDP"; }
uint32_t frame_source_dropped(void)  { return s_dropped; }
void frame_source_release(frame_t *f) { (void)f; /* single buffer, nothing to free */ }

static int is_stale(uint32_t id)
{
    if (s_active && (uint32_t)(s_cur_id - id) - 1u < STALE_WINDOW) return 1;  /* older than current */
    if (s_any_done && (uint32_t)(s_last_done - id) < STALE_WINDOW) return 1;  /* done or older */
    return 0;
}

static void start_frame(const udp_frame_hdr_t *h, const net_addr_t *from)
{
    if (s_active && s_have < s_count) s_dropped++;
    memset(s_got, 0, sizeof s_got);
    s_active = 1;
    s_cur_id = h->frame_id;
    s_count = h->chunk_count;
    s_have = 0;
    s_w = h->width;
    s_h = h->height;
    s_fmt = h->fmt;
    s_total = h->total_len;
    s_cur_peer = *from;
}

int frame_source_get(frame_t *f, uint32_t timeout_ms)
{
    for (;;) {
        net_addr_t from;
        int n = net_udp_recv(s_sock, s_rx, sizeof s_rx, &from, timeout_ms);
        if (n == 0) return 1;
        if (n < 0) return -1;

        udp_frame_hdr_t h;
        if (udp_frame_hdr_decode(s_rx, (size_t)n, &h) != 0) continue;

        uint32_t bpp = frame_bytes_per_pixel(h.fmt);
        if (bpp == 0 || h.total_len > FRAME_MAX_BYTES || h.chunk_count > UDP_MAX_CHUNKS) continue;
        if (h.total_len != (uint32_t)h.width * h.height * bpp) continue;
        uint32_t off = (uint32_t)h.chunk_idx * UDP_MAX_PAYLOAD;
        if (off + h.payload_len > h.total_len) continue;

        if (!s_active || h.frame_id != s_cur_id) {
            if (is_stale(h.frame_id)) continue;
            start_frame(&h, &from);
        }

        uint8_t bit = (uint8_t)(1u << (h.chunk_idx & 7u));
        if (s_got[h.chunk_idx >> 3] & bit) continue;   /* duplicate */
        s_got[h.chunk_idx >> 3] |= bit;
        memcpy(s_frame + off, s_rx + UDP_FRAME_HDR_SIZE, h.payload_len);
        s_have++;

        if (s_have == s_count) {
            s_active = 0;
            s_last_done = s_cur_id;
            s_any_done = 1;
            s_peer = s_cur_peer;
            s_have_peer = 1;
            f->data = s_frame;
            f->w = s_w;
            f->h = s_h;
            f->fmt = s_fmt;
            f->size = s_total;
            f->frame_id = s_cur_id;
            return 0;
        }
    }
}

int frame_source_udp_reply(const void *buf, size_t len)
{
    if (!s_have_peer) return -1;
    return net_udp_send(s_sock, buf, len, &s_peer) < 0 ? -1 : 0;
}

#endif /* FRAME_SOURCE == FRAME_SRC_UDP */
