// SPDX-License-Identifier: GPL-3.0-or-later
/*
  SITL CAN bus: UDP multicast 239.65.82.<bus>:57732, the packet format of
  pydronecan's "mcast" driver, so DroneCAN tools on the PC see the node:
      dronecan_gui_tool  (interface mcast:0)
      python -c "import dronecan; n = dronecan.make_node('mcast:0', node_id=100) ..."
  Packet: magic 0x2934, CRC-16-CCITT over the rest, flags (bit 0 = FD),
  32-bit id (bit 31 = extended), data. All little endian.
 */
#include "NP_HAL_SITL.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_SITL

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define SOCK_BAD INVALID_SOCKET
#define sock_close closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define SOCK_BAD (-1)
#define sock_close close
#endif

extern const NP_HAL::HAL& hal;

using namespace HALSITL;

static constexpr uint16_t MCAST_PORT = 57732;
static constexpr uint16_t MCAST_MAGIC = 0x2934;

static uint16_t crc16(const uint8_t *p, size_t n)
{
    uint16_t crc = 0xFFFF;
    while (n--) {
        crc ^= uint16_t(*p++) << 8;
        for (int i = 0; i < 8; i++) {
            crc = (crc & 0x8000) ? uint16_t((crc << 1) ^ 0x1021) : uint16_t(crc << 1);
        }
    }
    return crc;
}

bool CANIface::init(uint32_t bitrate)
{
    (void)bitrate;
    if (_rx_fd >= 0) {
        return true;
    }
    if (!net_init()) {
        return false;
    }
    const char *opt = hal.util->get_option("can-bus");
    const unsigned bus = opt ? unsigned(atoi(opt)) : 0U;
    char group[20];
    snprintf(group, sizeof(group), "239.65.82.%u", bus);

    sock_t rx = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sock_t tx = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (rx == SOCK_BAD || tx == SOCK_BAD) {
        return false;
    }
    int one = 1;
    setsockopt(rx, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&one), sizeof(one));
    sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_port = htons(MCAST_PORT);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(rx, reinterpret_cast<sockaddr *>(&a), sizeof(a)) != 0) {
        sock_close(rx);
        sock_close(tx);
        return false;
    }
    ip_mreq mreq {};
    inet_pton(AF_INET, group, &mreq.imr_multiaddr);
    mreq.imr_interface.s_addr = htonl(INADDR_ANY);
    setsockopt(rx, IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<const char *>(&mreq), sizeof(mreq));
    unsigned char loop = 1;
    setsockopt(tx, IPPROTO_IP, IP_MULTICAST_LOOP, reinterpret_cast<const char *>(&loop), sizeof(loop));

    sockaddr_in dst {};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(MCAST_PORT);
    inet_pton(AF_INET, group, &dst.sin_addr);
    // connected: send() goes to the group; and our source port is known, to
    // drop our own frames looped back
    connect(tx, reinterpret_cast<const sockaddr *>(&dst), sizeof(dst));
    sockaddr_in me {};
    socklen_t len = sizeof(me);
    getsockname(tx, reinterpret_cast<sockaddr *>(&me), &len);
    _own_port = ntohs(me.sin_port);

    _rx_fd = intptr_t(rx);
    _tx_fd = intptr_t(tx);
    hal.console->printf("CAN: SITL multicast bus %s:%u (pydronecan mcast:%u)\n", group, unsigned(MCAST_PORT), bus);
    return true;
}

bool CANIface::send(const NP_HAL_CANFrame &frame)
{
    if (_tx_fd < 0 || frame.dlc > 64) {
        return false;
    }
    uint8_t pkt[10 + 64];
    const uint16_t flags = frame.canfd ? 1 : 0;
    const uint32_t id = frame.id | (1UL << 31);
    pkt[0] = MCAST_MAGIC & 0xFF;
    pkt[1] = MCAST_MAGIC >> 8;
    pkt[4] = uint8_t(flags);
    pkt[5] = uint8_t(flags >> 8);
    for (int i = 0; i < 4; i++) {
        pkt[6 + i] = uint8_t(id >> (8 * i));
    }
    memcpy(&pkt[10], frame.data, frame.dlc);
    const uint16_t crc = crc16(&pkt[4], 6U + frame.dlc);
    pkt[2] = uint8_t(crc);
    pkt[3] = uint8_t(crc >> 8);
    return send_raw(pkt, 10U + frame.dlc);
}

bool CANIface::send_raw(const uint8_t *pkt, size_t len)
{
    return ::send(sock_t(_tx_fd), reinterpret_cast<const char *>(pkt), int(len), 0) == int(len);
}

bool CANIface::receive(NP_HAL_CANFrame &frame, uint32_t timeout_us)
{
    if (_rx_fd < 0) {
        return false;
    }
    for (;;) {
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(sock_t(_rx_fd), &fds);
        timeval tv {long(timeout_us / 1000000U), long(timeout_us % 1000000U)};
        if (select(int(_rx_fd) + 1, &fds, nullptr, nullptr, &tv) <= 0) {
            return false;
        }
        uint8_t pkt[10 + 64];
        sockaddr_in from {};
        socklen_t flen = sizeof(from);
        const int n = recvfrom(sock_t(_rx_fd), reinterpret_cast<char *>(pkt), sizeof(pkt), 0,
                               reinterpret_cast<sockaddr *>(&from), &flen);
        timeout_us = 0;
        if (n < 10 || ntohs(from.sin_port) == _own_port) {
            continue;       // short, or our own frame looped back
        }
        const uint16_t magic = uint16_t(pkt[0] | (pkt[1] << 8));
        const uint16_t crc = uint16_t(pkt[2] | (pkt[3] << 8));
        if (magic != MCAST_MAGIC || crc != crc16(&pkt[4], size_t(n) - 4U)) {
            continue;
        }
        uint32_t id = 0;
        for (int i = 0; i < 4; i++) {
            id |= uint32_t(pkt[6 + i]) << (8 * i);
        }
        frame.id = id & 0x1FFFFFFFU;
        frame.canfd = (pkt[4] & 1) != 0;
        frame.dlc = uint8_t(n - 10);
        memcpy(frame.data, &pkt[10], frame.dlc);
        return true;
    }
}

#endif
