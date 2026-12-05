// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "NP_HAL_Namespace.h"

class NP_HAL::HAL {
public:
    HAL(Console *_console, Scheduler *_scheduler, Util *_util,
        Network *_net, CANIface *_can, GFX2D *_gfx) :
        console(_console),
        scheduler(_scheduler),
        util(_util),
        net(_net),
        can(_can),
        gfx(_gfx)
    {}

    struct Callbacks {
        virtual void setup() = 0;
        virtual void loop() = 0;
    };

    virtual void run(int argc, char * const argv[], Callbacks *callbacks) const = 0;

    Console   *console;
    Scheduler *scheduler;
    Util      *util;
    Network   *net;     // nullptr if the board has no network
    CANIface  *can;     // nullptr if the board has no CAN
    GFX2D     *gfx;
};
