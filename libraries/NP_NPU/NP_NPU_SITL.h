// SPDX-License-Identifier: GPL-3.0-or-later
/*
  SITL NPU: the input tensor is sent to Tools/vision/nn_server.py, which runs
  the real .tflite model and returns the raw float32 output heads in the same
  layout the Neural-ART backend produces. Decoding stays in C++, so the code
  that runs on the board is the code tested on the PC.

  Server address: --npu-server=ip:port (default NP_NPU_SITL_SERVER:PORT)
 */
#pragma once

#include "NP_NPU_Backend.h"

#if NP_NPU_SITL_ENABLED

#include <NP_FrameLink/NP_FrameLink.h>

class NP_NPU_SITL : public NP_NPU_Backend {
public:
    explicit NP_NPU_SITL(const NP_NPU::ModelIO &io);

    bool init() override;
    const char *name() const override { return "sitl (nn_server.py)"; }
    bool start(const uint8_t *input) override;
    bool wait(uint32_t timeout_ms) override;
    const void *output() const override { return _out; }

private:
    NP_HAL::UDPSocket *_sock = nullptr;
    NP_HAL::UDPSocket::Address _server {};
    NP_FrameLink::Reassembler _reasm;
    uint32_t _request_id = 0;
    bool _warned = false;
    float _out[NP_NPU_MAX_OUTPUT_ELEMS];
    uint8_t _pkt[NP_FrameLink::PACKET_SIZE];
};

#endif
