// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Neural-ART NPU backend (STM32N6).

  The network is compiled by ST Edge AI Core into C code that programs the
  NPU (Tools/model/n6_model.py convert). It runs on ST's Neural-ART runtime
  (ll_aton). Neither is part of N6Pilot (ST license, not GPL compatible for
  distribution); the build takes them from your ST Edge AI Core install:

      ./waf configure --board N6570-DK --enable-npu-neuralart \
            --npu-model=build/models/<name>  [--npu-runtime=<dir>]

  Binaries built this way contain ST code: check ST's license before you
  distribute them.

  How it runs:
   - input_buffer() is the network's own input tensor (in NPU RAM), so the
     camera / DMA2D writes the image there directly
   - start() launches the first epochs and returns; the NPU raises an
     interrupt as epochs finish; wait() runs the remaining epochs
   - the outputs (one per detection head) stay int8 with their own
     scale / zero point; decoders threshold in the quantized domain

  The board side (NPU clocks, reset, bus security, NPU cache) is in
  NP_HAL_N6/npu_hw.cpp. UNTESTED on hardware.
 */
#pragma once

#include "NP_NPU_Backend.h"

#if NP_NPU_NEURALART_ENABLED

class NP_NPU_NeuralART : public NP_NPU_Backend {
public:
    using NP_NPU_Backend::NP_NPU_Backend;

    bool init() override;
    const char *name() const override { return "neural-art"; }
    uint8_t *input_buffer() override { return _input; }
    bool start(const uint8_t *input) override;
    bool wait(uint32_t timeout_ms) override;

    const void *output() const override { return _outputs[0].data; }
    uint8_t num_outputs() const override { return _num_outputs; }
    NP_NPU_Output output_at(uint8_t i) const override { return _outputs[i < _num_outputs ? i : 0]; }

private:
    bool step_until_waiting();

    uint8_t *_input = nullptr;
    uint8_t _num_outputs = 0;
    NP_NPU_Output _outputs[NP_NPU_MAX_OUTPUTS] {};
    bool _done = false;
};

#endif
