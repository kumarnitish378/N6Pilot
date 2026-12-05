// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Frames from the PC over UDP (NP_FrameLink), e.g. Tools/vision/udp_sender.py.
  Detection results are sent back to the sender ("N6RS" packet).
  Port: --camera-port=N (default NP_CAMERA_UDP_PORT)
 */
#pragma once

#include "NP_Camera_Backend.h"

#if NP_CAMERA_UDP_ENABLED

#include <NP_FrameLink/NP_FrameLink.h>

class NP_Camera_UDP : public NP_Camera_Backend {
public:
    static constexpr uint32_t MAX_FRAME_BYTES = NP_CAMERA_MAX_WIDTH * NP_CAMERA_MAX_HEIGHT * 3;

    explicit NP_Camera_UDP(const NP_HAL::ImageView &nn_input);

    bool init() override;
    const char *name() const override { return "udp"; }
    bool get_frame(NP_Camera::Frame &frame, uint32_t timeout_ms) override;
    bool send_reply(const uint8_t *data, size_t len) override;
    uint32_t dropped() const override { return _reasm.dropped(); }

private:
    NP_HAL::UDPSocket *_sock = nullptr;
    NP_FrameLink::Reassembler _reasm;
    NP_HAL::UDPSocket::Address _peer {};
    bool _have_peer = false;
    uint8_t _pkt[NP_FrameLink::PACKET_SIZE];
};

#endif
