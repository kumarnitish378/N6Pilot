// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_NPU_SITL.h"

#if NP_NPU_SITL_ENABLED

#include <stdlib.h>
#include <string.h>

extern const NP_HAL::HAL& hal;

NP_NPU_SITL::NP_NPU_SITL(const NP_NPU::ModelIO &io) :
    NP_NPU_Backend(io),
    _reasm(reinterpret_cast<uint8_t *>(_out), sizeof(_out))
{}

bool NP_NPU_SITL::init()
{
    _out_info = {NP_NPU_DType::F32, _io.out_elements, 1.0f, 0};

    // --npu-server=ip:port
    char ip[32] = NP_NPU_SITL_SERVER;
    uint16_t port = NP_NPU_SITL_PORT;
    const char *opt = hal.util->get_option("npu-server");
    if (opt != nullptr) {
        const char *colon = strchr(opt, ':');
        const size_t n = colon ? size_t(colon - opt) : strlen(opt);
        if (n == 0 || n >= sizeof(ip)) {
            return false;
        }
        memcpy(ip, opt, n);
        ip[n] = 0;
        if (colon) {
            port = uint16_t(atoi(colon + 1));
        }
    }
    if (hal.net == nullptr || !NP_HAL::UDPSocket::parse_address(ip, port, _server)) {
        return false;
    }
    _sock = hal.net->udp_socket();
    if (_sock == nullptr) {
        return false;
    }
    hal.console->printf("NPU: sitl, model runs in nn_server.py at %s:%u\n", ip, unsigned(port));
    return true;
}

bool NP_NPU_SITL::start(const uint8_t *input)
{
    _request_id++;
    return NP_FrameLink::send(*_sock, _server, _request_id, _io.in_width, _io.in_height,
                              NP_FrameLink::from_pixel_format(_io.in_format), input,
                              uint32_t(_io.in_width) * _io.in_height * NP_HAL::bytes_per_pixel(_io.in_format));
}

bool NP_NPU_SITL::wait(uint32_t timeout_ms)
{
    const uint32_t start_ms = NP_HAL::millis();
    for (;;) {
        const uint32_t elapsed = NP_HAL::millis() - start_ms;
        if (elapsed >= timeout_ms) {
            if (!_warned) {
                hal.console->printf("NPU: no reply from nn_server.py - is it running?\n");
                _warned = true;
            }
            return false;
        }
        NP_HAL::UDPSocket::Address from;
        const int32_t n = _sock->recvfrom(_pkt, sizeof(_pkt), from, timeout_ms - elapsed);
        if (n < 0) {
            return false;
        }
        if (n == 0 || !_reasm.feed(_pkt, size_t(n), from) || _reasm.frame_id() != _request_id) {
            continue;       // incomplete, or a late reply to an older request
        }
        if (_reasm.format() != NP_FrameLink::Format::F32 || _reasm.length() != _io.out_elements * 4) {
            hal.console->printf("NPU: nn_server returned %u bytes, expected %u - model mismatch?\n",
                                unsigned(_reasm.length()), unsigned(_io.out_elements * 4));
            return false;
        }
        _warned = false;
        return true;        // float32 little-endian on both sides
    }
}

#endif
