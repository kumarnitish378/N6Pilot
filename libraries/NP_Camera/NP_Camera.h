// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_Camera: delivers frames, and fills the NPU input tensor from each frame.

  Two outputs per frame:
   - the full-size image (for the display)
   - the NN input (model size), written into the NPU input buffer

  A backend that can produce the NN input in hardware does so directly
  (STM32N6 DCMIPP: pipe 1 = display, pipe 2 = downscaled NN tensor, zero CPU
  work). Otherwise the frontend scales the frame with hal.gfx (DMA2D on the
  STM32N6, software in SITL).
 */
#pragma once

#include <NP_Common/NP_Common.h>
#include <NP_HAL/NP_HAL.h>
#include "NP_Camera_config.h"

class NP_Camera_Backend;

class NP_Camera {
public:
    NP_Camera();
    CLASS_NO_COPY(NP_Camera);

    static NP_Camera *get_singleton() { return _singleton; }

    enum class Type : uint8_t {
        NONE        = 0,
        UDP         = 1,
        TESTPATTERN = 2,
        DCMIPP      = 3,
    };

    struct Frame {
        NP_HAL::ImageView image;
        uint32_t frame_id;
    };

    // nn_input: the NPU input buffer, filled for every frame
    bool init(Type type, const NP_HAL::ImageView &nn_input);
    static Type type_from_name(const char *name);
    static Type default_type();

    // wait up to timeout_ms for a frame; true with `frame` filled and the NN input written
    bool get_frame(Frame &frame, uint32_t timeout_ms);
    // done with the frame's image buffer
    void release();

    // reply to whoever sent the frame (UDP only); false if not supported
    bool send_reply(const uint8_t *data, size_t len);

    const char *name() const;
    uint32_t dropped() const;

private:
    static NP_Camera *_singleton;

    NP_Camera_Backend *_backend = nullptr;
    NP_HAL::ImageView _nn_input {};
};
