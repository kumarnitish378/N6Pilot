// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Neural-ART NPU backend (STM32N6). NOT IMPLEMENTED YET - needs the board.

  Plan:
   - the model is compiled with ST Edge AI Core (`stedgeai generate --target
     stm32n6 --st-neural-art`), which emits the network as C code plus the
     weights blob for external flash; Tools/scripts/n6_model.py will wrap it
   - input_buffer() returns the network's fixed input address in AXISRAM, so
     the DCMIPP camera pipe writes the tensor there directly (zero copy)
   - start() launches the epoch list, an NPU interrupt completes it; wait()
     sleeps with WFE until then
   - outputs stay int8 (dtype I8 + scale/zero point): decoders threshold in
     the quantized domain and dequantize only the few surviving candidates
   - licensing: check the ST runtime (ll_aton) license against GPLv3 before
     distributing binaries that link it
 */
#pragma once

#include "NP_NPU_Backend.h"

#if NP_NPU_NEURALART_ENABLED

class NP_NPU_NeuralART : public NP_NPU_Backend {
public:
    using NP_NPU_Backend::NP_NPU_Backend;

    bool init() override;
    const char *name() const override { return "neural-art"; }
    bool start(const uint8_t *input) override;
    bool wait(uint32_t timeout_ms) override;
    const void *output() const override { return _output; }

private:
    const void *_output = nullptr;
};

#endif
