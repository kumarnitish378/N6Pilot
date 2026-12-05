// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_NPU: runs a neural network on the inference accelerator.

  Inference is asynchronous so the CPU / DMA2D can do other work (e.g. draw
  the display) while the NPU runs:

      uint8_t *in = npu.input_image().data;   // camera / DMA2D writes here
      npu.start();                            // cleans D-cache, kicks the NPU
      ...                                     // other work
      if (npu.wait(100)) { decode(npu); }     // npu.num_outputs(), npu.output(i)

  The input buffer lives in NPU-local SRAM (HAL_NPU_RAM_SECTION) aligned to
  the cache line, so the camera pipeline can write it directly (zero copy).
 */
#pragma once

#include <NP_Common/NP_Common.h>
#include <NP_HAL/NP_HAL.h>
#include "NP_NPU_config.h"
#include "NP_NPU_Tensor.h"

class NP_NPU_Backend;

class NP_NPU {
public:
    NP_NPU();
    CLASS_NO_COPY(NP_NPU);

    static NP_NPU *get_singleton() { return _singleton; }

    enum class Type : uint8_t {
        NONE      = 0,
        STUB      = 1,
        SITL      = 2,
        NEURALART = 3,
    };

    struct ModelIO {
        uint16_t in_width;
        uint16_t in_height;
        NP_HAL::PixelFormat in_format;
        uint32_t out_elements;
    };

    // pick and start a backend; false if not available in this build
    bool init(Type type, const ModelIO &io);
    // "stub", "sitl", "neuralart" -> Type, NONE if unknown
    static Type type_from_name(const char *name);
    // first backend available in this build, in order NEURALART, SITL, STUB
    static Type default_type();

    // where the next input image must be written
    NP_HAL::ImageView input_image() const { return _input; }

    bool start();
    // true when the output of the last start() is ready
    bool wait(uint32_t timeout_ms);

    // output tensors of the last inference
    uint8_t num_outputs() const;
    NP_NPU_Output output(uint8_t i) const;

    const char *name() const;
    uint32_t last_inference_us() const { return _last_us; }

private:
    static NP_NPU *_singleton;

    NP_NPU_Backend *_backend = nullptr;
    NP_HAL::ImageView _input {};
    uint32_t _start_us = 0;
    uint32_t _last_us = 0;
    bool _busy = false;
};
