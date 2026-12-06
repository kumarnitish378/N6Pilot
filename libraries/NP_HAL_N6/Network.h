// SPDX-License-Identifier: GPL-3.0-or-later
// lwIP network on ETH1 for NP_HAL::Network. Internal to NP_HAL_N6.
#pragma once

#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6 && HAL_N6_ETH_ENABLED

struct udp_pcb;
struct pbuf;
struct ip4_addr;

namespace HALN6 {

class UDPSocket : public NP_HAL::UDPSocket {
public:
    bool open();
    bool bind(uint16_t port) override;
    int32_t sendto(const void *buf, size_t len, const Address &dst) override;
    int32_t recvfrom(void *buf, size_t len, Address &src, uint32_t timeout_ms) override;

    // lwIP receive callback (net thread, lwIP lock held)
    void received(struct pbuf *p, uint32_t ip, uint16_t port);

private:
    static constexpr uint8_t QUEUE = 16;
    struct udp_pcb *_pcb;
    struct {
        struct pbuf *p;
        uint32_t ip;
        uint16_t port;
    } _q[QUEUE];
    uint8_t _q_head, _q_tail;
    NP_HAL::BinarySemaphore _rx_event;
};

class Network : public NP_HAL::Network {
public:
    NP_HAL::UDPSocket *udp_socket() override;
    // ETH + lwIP + the "net" thread; from the main thread before setup()
    void start();

private:
    static void thread(void *arg);
    void loop();
    static constexpr uint8_t MAX_SOCKETS = 8;
    UDPSocket _sockets[MAX_SOCKETS];
    uint8_t _used;
};

// lwIP is not thread-safe: every call into it holds this lock
NP_HAL::Semaphore &lwip_lock();

} // namespace HALN6

#endif
