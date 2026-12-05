/*
 * frame_source_udp.c - receives frames as UDP chunks (see udp_proto.h) and
 * reassembles them. A frame with any missing chunk is dropped, never waited for.
 * Works unchanged on the board once net_udp.h is implemented there.
 */
#include "frame_source.h"

#if FRAME_SOURCE == FRAME_SRC_UDP

#include "net_udp.h"
#include "udp_chunk.h"

static int         s_sock = -1;
static uint8_t     s_rx[UDP_FRAME_HDR_SIZE + UDP_MAX_PAYLOAD];
static uint8_t     s_frame[FRAME_MAX_BYTES];
static udp_reasm_t s_reasm;
static net_addr_t  s_peer;
static int         s_have_peer;

int frame_source_init(void)
{
    udp_reasm_init(&s_reasm, s_frame, sizeof s_frame);
    s_sock = net_udp_open(UDP_FRAME_PORT);
    return s_sock < 0 ? -1 : 0;
}

const char *frame_source_name(void)   { return "UDP"; }
uint32_t frame_source_dropped(void)   { return s_reasm.dropped; }
void frame_source_release(frame_t *f) { (void)f; /* single buffer, nothing to free */ }

int frame_source_get(frame_t *f, uint32_t timeout_ms)
{
    for (;;) {
        net_addr_t from;
        int n = net_udp_recv(s_sock, s_rx, sizeof s_rx, &from, timeout_ms);
        if (n == 0) return 1;
        if (n < 0) return -1;
        if (!udp_reasm_feed(&s_reasm, s_rx, (size_t)n, &from)) continue;
        if (s_reasm.fmt == PIX_F32) continue;            /* not an image */

        s_peer = s_reasm.peer;
        s_have_peer = 1;
        f->data = s_frame;
        f->w = s_reasm.w;
        f->h = s_reasm.h;
        f->fmt = s_reasm.fmt;
        f->size = s_reasm.total;
        f->frame_id = s_reasm.done_id;
        return 0;
    }
}

int frame_source_udp_reply(const void *buf, size_t len)
{
    if (!s_have_peer) return -1;
    return net_udp_send(s_sock, buf, len, &s_peer) < 0 ? -1 : 0;
}

#endif /* FRAME_SOURCE == FRAME_SRC_UDP */
