// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace NP_HAL {
    class HAL;
    class Console;
    class UARTDriver;
    class Scheduler;
    class Util;
    class Network;
    class UDPSocket;
    class CANIface;
    class GFX2D;
    class BlockDevice;
    struct ImageView;

    // implemented by each HAL
    const HAL& get_HAL();
}
