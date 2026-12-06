// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_SerialManager.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const NP_HAL::HAL& hal;

NP_SerialManager *NP_SerialManager::_singleton;

NP_SerialManager::NP_SerialManager()
{
    _singleton = this;
}

const char *NP_SerialManager::protocol_name(Protocol p)
{
    switch (p) {
    case Protocol::MAVLINK: return "mavlink";
    case Protocol::RAW:     return "raw";
    default:                return "none";
    }
}

static NP_SerialManager::Protocol protocol_from_name(const char *s, NP_SerialManager::Protocol dflt)
{
    for (uint8_t i = 0; i <= NP_SERIALMANAGER_PROTOCOL_RAW; i++) {
        const auto p = NP_SerialManager::Protocol(i);
        if (strcmp(s, NP_SerialManager::protocol_name(p)) == 0) {
            return p;
        }
    }
    hal.console->printf("SerialManager: unknown protocol '%s'\n", s);
    return dflt;
}

void NP_SerialManager::init()
{
    if (_initialised) {
        return;
    }
    _initialised = true;
    static const struct {
        uint8_t protocol;
        uint32_t baud;
    } defaults[] = {
        {NP_SERIALMANAGER_PROTOCOL_NONE, 0},        // index 0: the console, not managed
        {NP_SERIAL1_PROTOCOL, NP_SERIAL1_BAUD},
        {NP_SERIAL2_PROTOCOL, NP_SERIAL2_BAUD},
        {NP_SERIAL3_PROTOCOL, NP_SERIAL3_BAUD},
    };
    for (uint8_t i = 1; i < NUM; i++) {
        Port &p = _ports[i];
        p.protocol = i < ARRAY_SIZE(defaults) ? Protocol(defaults[i].protocol) : Protocol::NONE;
        p.baud = i < ARRAY_SIZE(defaults) ? defaults[i].baud : 115200;
        char name[24];
        snprintf(name, sizeof(name), "serial%u-protocol", unsigned(i));
        const char *opt = hal.util->get_option(name);
        if (opt != nullptr) {
            p.protocol = protocol_from_name(opt, p.protocol);
        }
        snprintf(name, sizeof(name), "serial%u-baud", unsigned(i));
        opt = hal.util->get_option(name);
        if (opt != nullptr) {
            p.baud = uint32_t(atol(opt));
        }
        if (p.protocol == Protocol::NONE) {
            continue;
        }
        NP_HAL::UARTDriver *u = hal.serial(i);
        if (u == nullptr || !u->begin(p.baud)) {
            hal.console->printf("SerialManager: SERIAL%u (%s) not available\n", unsigned(i), protocol_name(p.protocol));
            continue;
        }
        p.uart = u;
        hal.console->printf("SerialManager: %s %s %lu baud\n", u->name(), protocol_name(p.protocol),
                            (unsigned long)p.baud);
    }
}

uint8_t NP_SerialManager::find_index(Protocol p, uint8_t instance) const
{
    for (uint8_t i = 1; i < NUM; i++) {
        if (_ports[i].uart != nullptr && _ports[i].protocol == p) {
            if (instance == 0) {
                return i;
            }
            instance--;
        }
    }
    return 0;
}

NP_HAL::UARTDriver *NP_SerialManager::find(Protocol p, uint8_t instance) const
{
    const uint8_t i = find_index(p, instance);
    return i != 0 ? _ports[i].uart : nullptr;
}
