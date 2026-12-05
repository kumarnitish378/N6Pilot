// SPDX-License-Identifier: GPL-3.0-or-later
/*
  MIPI CSI-2 camera through the STM32N6 DCMIPP. NOT IMPLEMENTED YET - needs
  the board (IMX335 sensor module on the STM32N6570-DK).

  Plan:
   - CSI-2 host + sensor init over I2C, ISP (demosaic, AWB, AEC) in DCMIPP
   - pipe 1: full frame RGB565 into a PSRAM double buffer for the display
   - pipe 2: hardware downscale + RGB888 straight into the NPU input buffer
     (fills_nn_input() = true: no CPU or DMA2D work per frame)
   - frame-end interrupt swaps buffers; get_frame() waits on it with WFE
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
    bool fills_nn_input() const override { return true; }
};

#endif
