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

bool net_init();     // Winsock start-up on Windows

/*
  Serial port as a TCP server: --serialN=tcp:PORT (default SERIAL1 tcp:5762,
  SERIAL2 tcp:5763). One client at a time, e.g.
  mavproxy.py --master=tcp:127.0.0.1:5762. Bytes written with no client
  connected are dropped, like a UART with nothing on the wire.
 */
class UARTDriver : public NP_HAL::UARTDriver {
public:
    explicit UARTDriver(uint8_t index) : _index(index) {}
    bool begin(uint32_t baud) override;
    bool is_open() const override { return _open; }
    uint32_t available() override;
    uint32_t read(uint8_t *buf, uint32_t len) override;
    bool wait_data(uint32_t timeout_ms) override;
    uint32_t txspace() override;
    uint32_t write(const uint8_t *buf, uint32_t len) override;
    const char *name() const override { return _name; }

private:
    static void rx_thread(void *arg);
    void rx_loop();

    static constexpr uint32_t RX_SIZE = 8192;
    uint8_t _index;
    bool _open;
    char _name[24];
    intptr_t _listen_fd = -1;
    volatile intptr_t _client_fd = -1;
    uint8_t _rx_buf[RX_SIZE];
    uint32_t _rx_head, _rx_tail;
    NP_HAL::Semaphore _sem;
    NP_HAL::BinarySemaphore _rx_event;
};

class CANIface : public NP_HAL::CANIface {
public:
    bool init(uint32_t bitrate) override;
    bool send(const NP_HAL_CANFrame &frame) override;
    bool receive(NP_HAL_CANFrame &frame, uint32_t timeout_us) override;
private:
    bool send_raw(const uint8_t *pkt, size_t len);
    intptr_t _rx_fd = -1;
    intptr_t _tx_fd = -1;
    uint16_t _own_port;
};

class HAL_SITL : public NP_HAL::HAL {
public:
    HAL_SITL();
    void run(int argc, char * const argv[], Callbacks *callbacks) const override;
    NP_HAL::UARTDriver *serial(uint8_t index) const override;
};

} // namespace HALSITL

#endif
