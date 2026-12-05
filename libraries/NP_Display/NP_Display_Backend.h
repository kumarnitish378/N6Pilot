// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "NP_Display.h"

class NP_Display_Backend {
public:
    NP_Display_Backend() = default;
    CLASS_NO_COPY(NP_Display_Backend);

    virtual bool init() = 0;
    virtual const char *name() const = 0;
    // show a finished framebuffer
    virtual void present(const NP_HAL::ImageView &fb, uint32_t frame_id) = 0;
};
