// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>

class NP_HAL::UDPSocket {
public:
    struct Address {
        uint32_t ip;        // IPv4, network byte order
        uint16_t port;      // host byte order
    };

    virtual bool bind(uint16_t port) = 0;
    // bytes sent, or -1
    virtual int32_t sendto(const void *buf, size_t len, const Address &dst) = 0;
    // bytes received, 0 on timeout, -1 on error
    virtual int32_t recvfrom(void *buf, size_t len, Address &src, uint32_t timeout_ms) = 0;

    // "a.b.c.d" -> Address. No OS calls, works on every HAL.
    static bool parse_address(const char *ip, uint16_t port, Address &out);
};

class NP_HAL::Network {
public:
    // a socket from the HAL's static pool, nullptr if none left / no network
    virtual UDPSocket *udp_socket() = 0;
};
