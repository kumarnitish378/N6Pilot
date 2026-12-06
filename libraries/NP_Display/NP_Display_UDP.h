// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Streams the framebuffer to Tools/vision/display_viewer.py (NP_FrameLink).
  Destination: --display-to=ip:port (default NP_DISPLAY_UDP_HOST:PORT)
 */
#pragma once

#include "NP_Display_Backend.h"

#if NP_DISPLAY_UDP_ENABLED

class NP_Display_UDP : public NP_Display_Backend {
public:
    bool init(const NP_HAL::ImageView &fb) override;
    const char *name() const override { return "udp"; }
    void present(const NP_HAL::ImageView &fb, uint32_t frame_id) override;

private:
    NP_HAL::UDPSocket *_sock = nullptr;
    NP_HAL::UDPSocket::Address _dst {};
};

#endif
