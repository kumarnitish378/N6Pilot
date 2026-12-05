// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>

struct NP_HAL_CANFrame {
    uint32_t id;            // 29-bit extended id (DroneCAN)
    uint8_t  data[64];
    uint8_t  dlc;           // data length in bytes
    bool     canfd;
};

class NP_HAL::CANIface {
public:
    virtual bool init(uint32_t bitrate) = 0;
    // true if queued for sending
    virtual bool send(const NP_HAL_CANFrame &frame) = 0;
    // true if a frame was received within timeout_us
    virtual bool receive(NP_HAL_CANFrame &frame, uint32_t timeout_us) = 0;
};
