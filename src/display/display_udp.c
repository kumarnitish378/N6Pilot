/*
 * display_udp.c - sends the RGB565 framebuffer to tools/display_viewer.py,
 * using the same chunk format as incoming frames (udp_proto.h).
 */
#include "app_config.h"

#if DISPLAY_SINK == DISPLAY_UDP

#include <string.h>
#include "display_sink.h"
#include "net_udp.h"
#include "udp_proto.h"

static uint16_t   s_fb[DISPLAY_W * DISPLAY_H];
static uint8_t    s_pkt[UDP_FRAME_HDR_SIZE + UDP_MAX_PAYLOAD];
static int        s_sock = -1;
static net_addr_t s_dst;

int display_init(void)
{
    s_sock = net_udp_open(0);
    if (s_sock < 0) return -1;
    return net_addr_from_string(UDP_DISPLAY_HOST, UDP_DISPLAY_PORT, &s_dst);
}

uint16_t *display_framebuffer(void) { return s_fb; }
const char *display_name(void)      { return "UDP -> " UDP_DISPLAY_HOST; }

int display_present(uint32_t frame_id)
{
    /* Framebuffer is sent as little-endian RGB565 (x86 and Cortex-M are both LE). */
    const uint8_t *src = (const uint8_t *)s_fb;
    const uint32_t total = (uint32_t)sizeof s_fb;
    udp_frame_hdr_t h;

    h.magic = UDP_FRAME_MAGIC;
    h.frame_id = frame_id;
    h.chunk_count = (uint16_t)((total + UDP_MAX_PAYLOAD - 1u) / UDP_MAX_PAYLOAD);
    h.width = DISPLAY_W;
    h.height = DISPLAY_H;
    h.fmt = PIX_RGB565;
    h.total_len = total;

    for (uint16_t i = 0; i < h.chunk_count; i++) {
        uint32_t off = (uint32_t)i * UDP_MAX_PAYLOAD;
        uint32_t len = total - off < UDP_MAX_PAYLOAD ? total - off : UDP_MAX_PAYLOAD;
        h.chunk_idx = i;
        h.payload_len = (uint16_t)len;
        udp_frame_hdr_encode(s_pkt, &h);
        memcpy(s_pkt + UDP_FRAME_HDR_SIZE, src + off, len);
        if (net_udp_send(s_sock, s_pkt, UDP_FRAME_HDR_SIZE + len, &s_dst) < 0) return -1;
    }
    return 0;
}

#endif /* DISPLAY_SINK == DISPLAY_UDP */
