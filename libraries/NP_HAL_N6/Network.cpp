// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Network for STM32N6: lwIP (NO_SYS) over the ETH1 driver.

  The "net" thread owns the receive path and lwIP's timers; it wakes on the
  Ethernet interrupt or every 10 ms. Application threads call lwIP (UDP send)
  under lwip_lock(). DHCP by default; the address is printed on the console.
  UNTESTED on hardware.
 */
#include "Network.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6 && HAL_N6_ETH_ENABLED

#include "eth.h"
#include "n6_regs.h"

#include <string.h>

#include <lwip/init.h>
#include <lwip/netif.h>
#include <lwip/etharp.h>
#include <lwip/dhcp.h>
#include <lwip/igmp.h>
#include <lwip/pbuf.h>
#include <lwip/timeouts.h>
#include <lwip/udp.h>
#include <netif/ethernet.h>

extern const NP_HAL::HAL& hal;

namespace HALN6 {

static NP_HAL::Semaphore _lwip_lock;
static NP_HAL::BinarySemaphore net_event;
static struct netif eth_netif;
static bool netif_ready;

NP_HAL::Semaphore &lwip_lock()
{
    return _lwip_lock;
}

static void eth_irq_cb(void *)
{
    net_event.signal_ISR();
}

// ---- lwIP netif ----
static err_t linkoutput(struct netif *, struct pbuf *p)
{
    const uint8_t *parts[8];
    uint16_t lens[8];
    uint8_t n = 0;
    for (struct pbuf *q = p; q != nullptr && n < 8; q = q->next) {
        parts[n] = static_cast<const uint8_t *>(q->payload);
        lens[n++] = q->len;
    }
    return eth_tx(parts, lens, n) ? ERR_OK : ERR_MEM;
}

static err_t netif_setup(struct netif *nif)
{
    static const uint8_t mac[6] = HAL_N6_ETH_MAC;
    nif->hwaddr_len = 6;
    memcpy(nif->hwaddr, mac, 6);
    nif->mtu = 1500;
    nif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET | NETIF_FLAG_IGMP;
    nif->name[0] = 'e';
    nif->name[1] = '0';
    nif->output = etharp_output;
    nif->linkoutput = linkoutput;
    return ERR_OK;
}

static void status_cb(struct netif *nif)
{
    if (netif_is_up(nif) && !ip4_addr_isany_val(*netif_ip4_addr(nif))) {
        char ip[16];
        ip4addr_ntoa_r(netif_ip4_addr(nif), ip, sizeof(ip));
        hal.console->printf("net: address %s\n", ip);
    }
}

static void set_static_address()
{
    ip4_addr_t ip, mask, gw;
    ip4addr_aton(HAL_N6_ETH_IP, &ip);
    ip4addr_aton(HAL_N6_ETH_NETMASK, &mask);
    ip4addr_aton(HAL_N6_ETH_GW, &gw);
    netif_set_addr(&eth_netif, &ip, &mask, &gw);
}

void Network::start()
{
    static const uint8_t mac[6] = HAL_N6_ETH_MAC;
    if (!eth_init(mac, eth_irq_cb, nullptr)) {
        hal.console->printf("net: Ethernet MAC did not start (no PHY clock?)\n");
        return;
    }
    {
        WITH_SEMAPHORE(_lwip_lock);
        lwip_init();
        netif_add(&eth_netif, nullptr, nullptr, nullptr, nullptr, netif_setup, ethernet_input);
        netif_set_default(&eth_netif);
        netif_set_status_callback(&eth_netif, status_cb);
        netif_set_up(&eth_netif);
        netif_ready = true;
    }
    hal.scheduler->thread_create(thread, this, "net", 6144, NP_HAL::Scheduler::Priority::HIGH);
}

void Network::thread(void *arg)
{
    static_cast<Network *>(arg)->loop();
}

void Network::loop()
{
    uint32_t last_link_ms = 0;
    uint32_t dhcp_start_ms = 0;
    bool link = false;
    bool fallback = false;
    for (;;) {
        net_event.wait(10);
        WITH_SEMAPHORE(_lwip_lock);
        const uint8_t *frame;
        uint32_t len;
        while ((len = eth_rx_peek(&frame)) != 0) {
            struct pbuf *p = pbuf_alloc(PBUF_RAW, uint16_t(len), PBUF_POOL);
            if (p != nullptr) {
                pbuf_take(p, frame, uint16_t(len));
                if (eth_netif.input(p, &eth_netif) != ERR_OK) {
                    pbuf_free(p);
                }
            }
            eth_rx_release();
        }
        sys_check_timeouts();

        const uint32_t now = NP_HAL::millis();
        if (now - last_link_ms >= 250) {
            last_link_ms = now;
            bool up;
            uint32_t mbps;
            if (eth_link_update(up, mbps) && up != link) {
                link = up;
                if (up) {
                    hal.console->printf("net: link up, %lu Mbit/s\n", (unsigned long)mbps);
                    netif_set_link_up(&eth_netif);
#if HAL_N6_ETH_DHCP
                    dhcp_start(&eth_netif);
                    dhcp_start_ms = now;
                    fallback = false;
#else
                    set_static_address();
#endif
                } else {
                    hal.console->printf("net: link down\n");
                    netif_set_link_down(&eth_netif);
                }
            }
        }
#if HAL_N6_ETH_DHCP
        if (link && !fallback && !dhcp_supplied_address(&eth_netif) && now - dhcp_start_ms > 10000) {
            hal.console->printf("net: no DHCP answer, using %s\n", HAL_N6_ETH_IP);
            dhcp_stop(&eth_netif);
            set_static_address();
            fallback = true;
        }
#endif
    }
}

NP_HAL::UDPSocket *Network::udp_socket()
{
    if (!netif_ready || _used >= MAX_SOCKETS || !_sockets[_used].open()) {
        return nullptr;
    }
    return &_sockets[_used++];
}

// ---- UDP sockets ----
static void udp_recv_cb(void *arg, struct udp_pcb *, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    static_cast<UDPSocket *>(arg)->received(p, ip4_addr_get_u32(addr), port);
}

bool UDPSocket::open()
{
    WITH_SEMAPHORE(_lwip_lock);
    _pcb = udp_new();
    if (_pcb == nullptr) {
        return false;
    }
    udp_recv(_pcb, udp_recv_cb, this);
    return udp_bind(_pcb, IP4_ADDR_ANY, 0) == ERR_OK;      // ephemeral port, so replies arrive
}

bool UDPSocket::bind(uint16_t port)
{
    WITH_SEMAPHORE(_lwip_lock);
    return udp_bind(_pcb, IP4_ADDR_ANY, port) == ERR_OK;
}

void UDPSocket::received(struct pbuf *p, uint32_t ip, uint16_t port)
{
    const uint8_t next = uint8_t((_q_head + 1U) % QUEUE);
    if (next == _q_tail) {
        pbuf_free(p);           // queue full: drop
        return;
    }
    _q[_q_head].p = p;
    _q[_q_head].ip = ip;
    _q[_q_head].port = port;
    _q_head = next;
    _rx_event.signal();
}

int32_t UDPSocket::sendto(const void *buf, size_t len, const Address &dst)
{
    if (len > 0xFFFFU) {
        return -1;
    }
    WITH_SEMAPHORE(_lwip_lock);
    struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, uint16_t(len), PBUF_RAM);
    if (p == nullptr) {
        return -1;
    }
    memcpy(p->payload, buf, len);
    ip_addr_t to;
    ip4_addr_set_u32(&to, dst.ip);
    const err_t err = udp_sendto(_pcb, p, &to, dst.port);
    pbuf_free(p);
    return err == ERR_OK ? int32_t(len) : -1;
}

int32_t UDPSocket::recvfrom(void *buf, size_t len, Address &src, uint32_t timeout_ms)
{
    for (;;) {
        {
            WITH_SEMAPHORE(_lwip_lock);
            if (_q_tail != _q_head) {
                struct pbuf *p = _q[_q_tail].p;
                src.ip = _q[_q_tail].ip;
                src.port = _q[_q_tail].port;
                _q_tail = uint8_t((_q_tail + 1U) % QUEUE);
                const uint16_t n = pbuf_copy_partial(p, buf, uint16_t(MIN_U32(len, 0xFFFFU)), 0);
                pbuf_free(p);
                return n;
            }
        }
        if (timeout_ms == 0 || !_rx_event.wait(timeout_ms)) {
            return 0;
        }
        timeout_ms = 0;
    }
}

} // namespace HALN6

// ---- lwIP platform hooks ----
extern "C" uint32_t sys_now(void)
{
    return NP_HAL::millis();
}

extern "C" void np_lwip_assert(const char *msg, const char *file, int line)
{
    NP_HAL::panic("lwIP assert %s at %s:%d\n", msg, file, line);
}

#endif
