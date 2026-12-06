// SPDX-License-Identifier: GPL-3.0-or-later
/*
  MIPI CSI-2 camera through the STM32N6 DCMIPP (IMX335 module on the
  STM32N6570-DK). UNTESTED on hardware; the register work is in
  libraries/NP_HAL_N6/camera.cpp.

   - pipe 1: full frame, demosaiced and downsized in hardware to
     NP_CAMERA_DCMIPP_WIDTH x HEIGHT RGB565 (display), three PSRAM buffers
   - pipe 2: decimated + downsized in hardware to the model input size,
     RGB888 straight into the NPU input buffer (fills_nn_input() = true: no
     CPU or DMA2D work per frame)
   - simple auto exposure from the mean brightness of the NN image
 */
#pragma once

#include "NP_Camera_Backend.h"

#if NP_CAMERA_DCMIPP_ENABLED

class NP_Camera_DCMIPP : public NP_Camera_Backend {
public:
    using NP_Camera_Backend::NP_Camera_Backend;

    bool init() override;
    const char *name() const override { return "dcmipp"; }
    bool get_frame(NP_Camera::Frame &frame, uint32_t timeout_ms) override;
    void release() override;
    bool fills_nn_input() const override { return true; }
    uint32_t dropped() const override;

private:
    uint8_t mean_luma() const;
    uint32_t _frames;
};

#endif
