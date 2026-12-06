// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "NP_Display.h"

class NP_Display_Backend {
public:
    NP_Display_Backend() = default;
    CLASS_NO_COPY(NP_Display_Backend);

    // fb: the first framebuffer the frontend draws into
    virtual bool init(const NP_HAL::ImageView &fb) = 0;
    virtual const char *name() const = 0;
    // show a finished framebuffer
    virtual void present(const NP_HAL::ImageView &fb, uint32_t frame_id) = 0;
    // true: present() keeps showing fb, so the frontend draws the next frame
    // into its other buffer (after wait_ready())
    virtual bool double_buffered() const { return false; }
    // the buffer shown before the last present() is no longer read
    virtual void wait_ready() {}
};
