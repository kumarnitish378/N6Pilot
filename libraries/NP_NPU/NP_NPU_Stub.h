// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Stand-in "model" so the whole pipeline runs without a network: splits the
  input into a GRID x GRID grid and reports the brightest cell.
  Output (7 floats): n=1, cls, score, cx, cy, w, h (normalized 0..1).
 */
#pragma once

#include "NP_NPU_Backend.h"

#if NP_NPU_STUB_ENABLED

class NP_NPU_Stub : public NP_NPU_Backend {
public:
    using NP_NPU_Backend::NP_NPU_Backend;

    static constexpr uint32_t OUTPUT_ELEMS = 7;

    bool init() override;
    const char *name() const override { return "stub"; }
    bool start(const uint8_t *input) override;
    bool wait(uint32_t timeout_ms) override { (void)timeout_ms; return true; }
    const void *output() const override { return _out; }

private:
    float _out[OUTPUT_ELEMS];
};

#endif
