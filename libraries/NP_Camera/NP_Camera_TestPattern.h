// SPDX-License-Identifier: GPL-3.0-or-later
// Moving bright square on a dark gradient: exercises the pipeline without a sensor.
#pragma once

#include "NP_Camera_Backend.h"

#if NP_CAMERA_TESTPATTERN_ENABLED

class NP_Camera_TestPattern : public NP_Camera_Backend {
public:
    using NP_Camera_Backend::NP_Camera_Backend;

    static constexpr uint16_t WIDTH = 320;
    static constexpr uint16_t HEIGHT = 240;
    static constexpr uint32_t FRAME_INTERVAL_MS = 33;

    bool init() override;
    const char *name() const override { return "testpattern"; }
    bool get_frame(NP_Camera::Frame &frame, uint32_t timeout_ms) override;

private:
    uint32_t _frame_id = 0;
    uint32_t _last_ms = 0;
};

#endif
