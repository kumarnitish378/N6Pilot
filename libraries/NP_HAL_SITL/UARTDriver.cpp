// SPDX-License-Identifier: GPL-3.0-or-later
// SITL serial ports: TCP server per port (see NP_HAL_SITL.h)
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
#define SEND_FLAGS 0
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define SOCK_BAD (-1)
#define sock_close close
#define SEND_FLAGS MSG_NOSIGNAL
#endif

extern const NP_HAL::HAL& hal;

using namespace HALSITL;

bool UARTDriver::begin(uint32_t baud)
{
    (void)baud;
    if (_open) {
        return true;
    }
    char opt[16];
    snprintf(opt, sizeof(opt), "serial%u", unsigned(_index));
    const char *spec = hal.util->get_option(opt);
    uint16_t port = uint16_t(5760 + 1 + _index);
    if (spec != nullptr) {
        if (strcmp(spec, "none") == 0) {
            return false;
        }
        if (strncmp(spec, "tcp:", 4) != 0) {
            hal.console->printf("SITL: --%s: only tcp:PORT is supported\n", opt);
            return false;
        }
        port = uint16_t(atoi(spec + 4));
    }
    if (!net_init()) {
        return false;
    }
    sock_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == SOCK_BAD) {
        return false;
    }
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&one), sizeof(one));
    sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(port);
    if (bind(s, reinterpret_cast<sockaddr *>(&a), sizeof(a)) != 0 || listen(s, 1) != 0) {
        hal.console->printf("SITL: SERIAL%u cannot listen on tcp:%u\n", unsigned(_index), unsigned(port));
        sock_close(s);
        return false;
    }
    _listen_fd = intptr_t(s);
    snprintf(_name, sizeof(_name), "SERIAL%u(tcp:%u)", unsigned(_index), unsigned(port));
    _open = true;
    hal.scheduler->thread_create(rx_thread, this, "serial_rx", 16384, NP_HAL::Scheduler::Priority::HIGH);
    return true;
}

void UARTDriver::rx_thread(void *arg)
{
    static_cast<UARTDriver *>(arg)->rx_loop();
}

void UARTDriver::rx_loop()
{
    for (;;) {
        sock_t c = accept(sock_t(_listen_fd), nullptr, nullptr);
        if (c == SOCK_BAD) {
            hal.scheduler->delay(100);
            continue;
        }
        int one = 1;
        setsockopt(c, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&one), sizeof(one));
        _client_fd = intptr_t(c);
        uint8_t buf[1024];
        for (;;) {
            const int n = recv(c, reinterpret_cast<char *>(buf), sizeof(buf), 0);
            if (n <= 0) {
                break;
            }
            {
                WITH_SEMAPHORE(_sem);
                for (int i = 0; i < n; i++) {
                    const uint32_t next = (_rx_head + 1U) % RX_SIZE;
                    if (next == _rx_tail) {
                        break;      // full: drop, like a UART overrun
                    }
                    _rx_buf[_rx_head] = buf[i];
                    _rx_head = next;
                }
            }
            _rx_event.signal();
        }
        _client_fd = -1;
        sock_close(c);
    }
}

uint32_t UARTDriver::available()
{
    WITH_SEMAPHORE(_sem);
    return (_rx_head + RX_SIZE - _rx_tail) % RX_SIZE;
}

uint32_t UARTDriver::read(uint8_t *buf, uint32_t len)
{
    WITH_SEMAPHORE(_sem);
    uint32_t n = 0;
    while (n < len && _rx_tail != _rx_head) {
        buf[n++] = _rx_buf[_rx_tail];
        _rx_tail = (_rx_tail + 1U) % RX_SIZE;
    }
    _rx_bytes += n;
    return n;
}

bool UARTDriver::wait_data(uint32_t timeout_ms)
{
    if (available() > 0) {
        return true;
    }
    return _rx_event.wait(timeout_ms) && available() > 0;
}

uint32_t UARTDriver::txspace()
{
    return 4096;
}

uint32_t UARTDriver::write(const uint8_t *buf, uint32_t len)
{
    const intptr_t c = _client_fd;
    if (!_open || c < 0) {
        _tx_dropped += len;
        return len;
    }
    WITH_SEMAPHORE(_sem);
    const int n = send(sock_t(c), reinterpret_cast<const char *>(buf), int(len), SEND_FLAGS);
    if (n > 0) {
        _tx_bytes += uint32_t(n);
    }
    return len;
}

#endif
