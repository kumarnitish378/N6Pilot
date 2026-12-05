// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "NP_Camera.h"

class NP_Camera_Backend {
public:
    explicit NP_Camera_Backend(const NP_HAL::ImageView &nn_input) : _nn_input(nn_input) {}
    CLASS_NO_COPY(NP_Camera_Backend);

    virtual bool init() = 0;
    virtual const char *name() const = 0;
    virtual bool get_frame(NP_Camera::Frame &frame, uint32_t timeout_ms) = 0;
    virtual void release() {}

    // true if get_frame() already wrote the NN input (hardware resize)
    virtual bool fills_nn_input() const { return false; }

    virtual bool send_reply(const uint8_t *data, size_t len) { (void)data; (void)len; return false; }
    virtual uint32_t dropped() const { return 0; }

protected:
    const NP_HAL::ImageView _nn_input;
};
