// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "NP_NPU.h"

class NP_NPU_Backend {
public:
    explicit NP_NPU_Backend(const NP_NPU::ModelIO &io) : _io(io) {}
    CLASS_NO_COPY(NP_NPU_Backend);

    virtual bool init() = 0;
    virtual const char *name() const = 0;

    // Input buffer. The default is a static buffer in NPU RAM; a backend whose
    // network has a fixed input address (Neural-ART) overrides this.
    virtual uint8_t *input_buffer();

    virtual bool start(const uint8_t *input) = 0;
    virtual bool wait(uint32_t timeout_ms) = 0;

    virtual const void *output() const = 0;
    const NP_NPU_TensorInfo &output_info() const { return _out_info; }

    // networks with several output tensors override these
    virtual uint8_t num_outputs() const { return 1; }
    virtual NP_NPU_Output output_at(uint8_t i) const {
        return i == 0 ? NP_NPU_Output{output(), _out_info} : NP_NPU_Output{nullptr, _out_info};
    }

protected:
    const NP_NPU::ModelIO _io;
    NP_NPU_TensorInfo _out_info {NP_NPU_DType::F32, 0, 1.0f, 0};
};
