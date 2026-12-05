// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_Camera_DCMIPP.h"

#if NP_CAMERA_DCMIPP_ENABLED

extern const NP_HAL::HAL& hal;

bool NP_Camera_DCMIPP::init()
{
    // TODO: CSI-2 PHY, sensor over I2C, DCMIPP pipes 1 and 2
    hal.console->printf("Camera: DCMIPP backend not implemented yet\n");
    return false;
}

bool NP_Camera_DCMIPP::get_frame(NP_Camera::Frame &frame, uint32_t timeout_ms)
{
    (void)frame;
    (void)timeout_ms;
    return false;
}

#endif
