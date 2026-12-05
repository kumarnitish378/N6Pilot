// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_HAL.h"

bool NP_HAL::UDPSocket::parse_address(const char *ip, uint16_t port, Address &out)
{
    uint8_t octets[4];
    for (uint8_t i = 0; i < 4; i++) {
        uint32_t v = 0;
        uint8_t digits = 0;
        while (*ip >= '0' && *ip <= '9') {
            v = v * 10 + uint32_t(*ip++ - '0');
            if (++digits > 3 || v > 255) {
                return false;
            }
        }
        if (digits == 0 || (i < 3 ? *ip++ != '.' : *ip != '\0')) {
            return false;
        }
        octets[i] = uint8_t(v);
    }
    // network byte order in memory: first octet first
    out.ip = uint32_t(octets[0]) | (uint32_t(octets[1]) << 8) | (uint32_t(octets[2]) << 16) | (uint32_t(octets[3]) << 24);
    out.port = port;
    return true;
}
