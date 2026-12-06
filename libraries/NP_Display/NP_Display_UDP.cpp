// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_Display_UDP.h"

#if NP_DISPLAY_UDP_ENABLED

#include <NP_FrameLink/NP_FrameLink.h>
#include <stdlib.h>
#include <string.h>

extern const NP_HAL::HAL& hal;

bool NP_Display_UDP::init(const NP_HAL::ImageView &fb)
{
    (void)fb;
    char ip[32] = NP_DISPLAY_UDP_HOST;
    uint16_t port = NP_DISPLAY_UDP_PORT;
    const char *opt = hal.util->get_option("display-to");
    if (opt != nullptr) {
        const char *colon = strchr(opt, ':');
        const size_t n = colon ? size_t(colon - opt) : strlen(opt);
        if (n == 0 || n >= sizeof(ip)) {
            return false;
        }
        memcpy(ip, opt, n);
        ip[n] = 0;
        if (colon) {
            port = uint16_t(atoi(colon + 1));
        }
    }
    if (hal.net == nullptr || !NP_HAL::UDPSocket::parse_address(ip, port, _dst)) {
        return false;
    }
    _sock = hal.net->udp_socket();
    if (_sock == nullptr) {
        return false;
    }
    hal.console->printf("Display: streaming to %s:%u (display_viewer.py)\n", ip, unsigned(port));
    return true;
}

void NP_Display_UDP::present(const NP_HAL::ImageView &fb, uint32_t frame_id)
{
    NP_FrameLink::send(*_sock, _dst, frame_id, fb.width, fb.height,
                       NP_FrameLink::from_pixel_format(fb.format), fb.data, fb.size_bytes());
}

#endif
