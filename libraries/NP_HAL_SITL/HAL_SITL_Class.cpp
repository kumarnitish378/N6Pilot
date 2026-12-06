// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_HAL_SITL.h"
#include "SDCard.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_SITL

#include <stdio.h>
#include <string.h>

using namespace HALSITL;

static Console sitl_console;
static Scheduler sitl_scheduler;
static Util sitl_util;
static Network sitl_network;
static NP_HAL::GFX2D_Software sitl_gfx;
static CANIface sitl_can;
static SDCard sitl_sdcard;

HAL_SITL::HAL_SITL() :
    NP_HAL::HAL(&sitl_console, &sitl_scheduler, &sitl_util, &sitl_network,
                &sitl_can,      // UDP multicast, pydronecan "mcast"
                &sitl_gfx,
                &sitl_sdcard)   // --sd-image=FILE
{}

void HAL_SITL::run(int argc, char * const argv[], Callbacks *callbacks) const
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    sitl_util.set_args(argc, argv);
    callbacks->setup();
    for (;;) {
        callbacks->loop();
    }
}

static UARTDriver sitl_serial1(1);
static UARTDriver sitl_serial2(2);

NP_HAL::UARTDriver *HAL_SITL::serial(uint8_t index) const
{
    switch (index) {
    case 1: return &sitl_serial1;
    case 2: return &sitl_serial2;
    default: return nullptr;
    }
}

static const HAL_SITL hal_sitl;

const NP_HAL::HAL& NP_HAL::get_HAL()
{
    return hal_sitl;
}

// ---- Console ----
void Console::write(const uint8_t *buf, size_t len)
{
    fwrite(buf, 1, len, stdout);
}

// ---- Util ----
const char *Util::get_option(const char *name) const
{
    // --name=value -> "value", bare --name -> ""
    const size_t n = strlen(name);
    for (int i = 1; i < _argc; i++) {
        const char *a = _argv[i];
        if (a[0] == '-' && a[1] == '-' && strncmp(a + 2, name, n) == 0) {
            if (a[2 + n] == '=') {
                return a + 3 + n;
            }
            if (a[2 + n] == 0) {
                return a + 2 + n;
            }
        }
    }
    return nullptr;
}

void Util::get_unique_id(uint8_t id[16]) const
{
    memset(id, 0, 16);
    memcpy(id, "N6PILOT-SITL", 12);
}

#endif
