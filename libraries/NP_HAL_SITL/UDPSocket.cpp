// SPDX-License-Identifier: GPL-3.0-or-later
// UDP sockets for SITL: Winsock2 on Windows, BSD sockets elsewhere
#include "NP_HAL_SITL.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_SITL

#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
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

using namespace HALSITL;

bool HALSITL::net_init()
{
#ifdef _WIN32
    static bool done;
    if (!done) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            return false;
        }
        done = true;
    }
#endif
    return true;
}

NP_HAL::UDPSocket *Network::udp_socket()
{
    if (_used >= MAX_SOCKETS || !_sockets[_used].open()) {
        return nullptr;
    }
    return &_sockets[_used++];
}

bool UDPSocket::open()
{
    if (!net_init()) {
        return false;
    }
    sock_t s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == SOCK_BAD) {
        return false;
    }
    // a 640x480 frame is ~660 datagrams arriving back to back
    int rcvbuf = 8 * 1024 * 1024;
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char *>(&rcvbuf), sizeof(rcvbuf));
#ifdef _WIN32
    // don't let ICMP "port unreachable" break later recvfrom() calls
    BOOL report = FALSE;
    DWORD ret = 0;
    WSAIoctl(s, SIO_UDP_CONNRESET, &report, sizeof(report), nullptr, 0, &ret, nullptr, nullptr);
#endif
    _fd = intptr_t(s);
    return true;
}

bool UDPSocket::bind(uint16_t port)
{
    sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(port);
    return ::bind(sock_t(_fd), reinterpret_cast<sockaddr *>(&a), sizeof(a)) == 0;
}

int32_t UDPSocket::sendto(const void *buf, size_t len, const Address &dst)
{
    sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = dst.ip;
    a.sin_port = htons(dst.port);
    const int n = ::sendto(sock_t(_fd), static_cast<const char *>(buf), int(len), 0,
                           reinterpret_cast<sockaddr *>(&a), sizeof(a));
    return n < 0 ? -1 : n;
}

int32_t UDPSocket::recvfrom(void *buf, size_t len, Address &src, uint32_t timeout_ms)
{
    const sock_t s = sock_t(_fd);
    fd_set rd;
    FD_ZERO(&rd);
    FD_SET(s, &rd);
    timeval tv;
    tv.tv_sec = long(timeout_ms / 1000U);
    tv.tv_usec = long((timeout_ms % 1000U) * 1000U);
    const int r = select(int(s + 1), &rd, nullptr, nullptr, &tv);
    if (r <= 0) {
        return r == 0 ? 0 : -1;
    }
    sockaddr_in a {};
    socklen_t alen = sizeof(a);
    const int n = ::recvfrom(s, static_cast<char *>(buf), int(len), 0, reinterpret_cast<sockaddr *>(&a), &alen);
    if (n < 0) {
        return -1;
    }
    src.ip = a.sin_addr.s_addr;
    src.port = ntohs(a.sin_port);
    return n;
}

#endif
