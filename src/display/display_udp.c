/*
 * display_udp.c - sends the RGB565 framebuffer to tools/display_viewer.py,
 * using the same chunk format as incoming frames (udp_proto.h).
 */
#include "app_config.h"

#if DISPLAY_SINK == DISPLAY_UDP

#include "display_sink.h"
#include "net_udp.h"
#include "udp_chunk.h"

static uint16_t   s_fb[DISPLAY_W * DISPLAY_H];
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
    /* Little-endian RGB565 (x86 and Cortex-M are both LE). */
    return udp_send_chunked(s_sock, &s_dst, frame_id, DISPLAY_W, DISPLAY_H, PIX_RGB565,
                            (const uint8_t *)s_fb, (uint32_t)sizeof s_fb);
}

#endif /* DISPLAY_SINK == DISPLAY_UDP */
