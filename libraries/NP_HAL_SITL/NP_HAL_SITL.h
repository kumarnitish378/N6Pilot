// SPDX-License-Identifier: GPL-3.0-or-later
// SITL HAL: runs N6Pilot applications on the PC (Windows / Linux)
#pragma once

#include <NP_HAL/NP_HAL.h>

#if CONFIG_HAL_BOARD == HAL_BOARD_SITL

namespace HALSITL {

class Console : public NP_HAL::Console {
public:
    void write(const uint8_t *buf, size_t len) override;
};

class Scheduler : public NP_HAL::Scheduler {
public:
    void delay(uint32_t ms) override;
    void delay_microseconds(uint32_t us) override;
    bool thread_create(ThreadFn fn, void *arg, const char *name,
                       uint32_t stack_bytes, Priority prio) override;
};

class Util : public NP_HAL::Util {
public:
    void set_args(int argc, char * const argv[]) { _argc = argc; _argv = argv; }
    const char *get_option(const char *name) const override;
    void get_unique_id(uint8_t id[16]) const override;
private:
    int _argc;
    char * const *_argv;
};

class UDPSocket : public NP_HAL::UDPSocket {
public:
    bool open();
    bool bind(uint16_t port) override;
    int32_t sendto(const void *buf, size_t len, const Address &dst) override;
    int32_t recvfrom(void *buf, size_t len, Address &src, uint32_t timeout_ms) override;
private:
    intptr_t _fd = -1;
};

class Network : public NP_HAL::Network {
public:
    NP_HAL::UDPSocket *udp_socket() override;
private:
    static constexpr uint8_t MAX_SOCKETS = 8;
    UDPSocket _sockets[MAX_SOCKETS];
    uint8_t _used;
};

class HAL_SITL : public NP_HAL::HAL {
public:
    HAL_SITL();
    void run(int argc, char * const argv[], Callbacks *callbacks) const override;
};

} // namespace HALSITL

#endif
