// SPDX-License-Identifier: GPL-3.0-or-later
// Description of an NPU output tensor, shared by NP_NPU and the decoders.
#pragma once

#include <stdint.h>

enum class NP_NPU_DType : uint8_t {
    F32 = 0,    // float32 (already dequantized)
    I8  = 1,    // int8, real = scale * (q - zero_point)
    U8  = 2,    // uint8, real = scale * (q - zero_point)
};

struct NP_NPU_TensorInfo {
    NP_NPU_DType dtype;
    uint32_t elements;
    float scale;            // quantized types only
    int32_t zero_point;

    float dequant(const void *data, uint32_t i) const {
        switch (dtype) {
        case NP_NPU_DType::I8: return scale * float(int32_t(static_cast<const int8_t *>(data)[i]) - zero_point);
        case NP_NPU_DType::U8: return scale * float(int32_t(static_cast<const uint8_t *>(data)[i]) - zero_point);
        default:               return static_cast<const float *>(data)[i];
        }
    }
};

// One output tensor of a network: data + how to read it. A network may have
// several (e.g. one per detection head), each with its own quantization.
struct NP_NPU_Output {
    const void *data;
    NP_NPU_TensorInfo info;
};
