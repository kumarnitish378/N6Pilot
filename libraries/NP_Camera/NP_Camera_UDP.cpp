// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_Camera_UDP.h"

#if NP_CAMERA_UDP_ENABLED

#include <stdlib.h>

extern const NP_HAL::HAL& hal;

// frame being assembled; external RAM on boards that have it
static uint8_t frame_buffer[NP_Camera_UDP::MAX_FRAME_BYTES] HAL_EXT_RAM_SECTION;

NP_Camera_UDP::NP_Camera_UDP(const NP_HAL::ImageView &nn_input) :
    NP_Camera_Backend(nn_input),
    _reasm(frame_buffer, sizeof(frame_buffer))
{}

bool NP_Camera_UDP::init()
{
    if (hal.net == nullptr || (_sock = hal.net->udp_socket()) == nullptr) {
        return false;
    }
    const char *opt = hal.util->get_option("camera-port");
    const uint16_t port = opt ? uint16_t(atoi(opt)) : NP_CAMERA_UDP_PORT;
    if (!_sock->bind(port)) {
        hal.console->printf("Camera: cannot bind UDP port %u\n", unsigned(port));
        return false;
    }
    hal.console->printf("Camera: waiting for frames on UDP port %u\n", unsigned(port));
    return true;
}

bool NP_Camera_UDP::get_frame(NP_Camera::Frame &frame, uint32_t timeout_ms)
{
    const uint32_t start_ms = NP_HAL::millis();
    for (;;) {
        const uint32_t elapsed = NP_HAL::millis() - start_ms;
        if (elapsed >= timeout_ms) {
            return false;
        }
        NP_HAL::UDPSocket::Address from;
        const int32_t n = _sock->recvfrom(_pkt, sizeof(_pkt), from, timeout_ms - elapsed);
        if (n <= 0) {
            if (n < 0) {
                return false;
            }
            continue;
        }
        if (!_reasm.feed(_pkt, size_t(n), from)) {
            continue;
        }
        const NP_HAL::PixelFormat fmt = NP_FrameLink::to_pixel_format(_reasm.format());
        if (fmt == NP_HAL::PixelFormat::NONE || _reasm.width() > NP_CAMERA_MAX_WIDTH ||
            _reasm.height() > NP_CAMERA_MAX_HEIGHT) {
            continue;
        }
        frame.image = NP_HAL::ImageView::make(frame_buffer, _reasm.width(), _reasm.height(), fmt);
        frame.frame_id = _reasm.frame_id();
        _peer = _reasm.peer();
        _have_peer = true;
        return true;
    }
}

bool NP_Camera_UDP::send_reply(const uint8_t *data, size_t len)
{
    return _have_peer && _sock->sendto(data, len, _peer) == int32_t(len);
}

#endif
