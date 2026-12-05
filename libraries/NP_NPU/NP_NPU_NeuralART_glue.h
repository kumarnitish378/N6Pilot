// SPDX-License-Identifier: GPL-3.0-or-later
/*
  C interface between NP_NPU_NeuralART (C++) and ST's Neural-ART runtime
  plus the network C code that ST Edge AI Core generates. Only the glue
  file (NP_NPU_NeuralART_glue.c) includes the runtime headers.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum np_na_dtype {
    NP_NA_OTHER = 0,
    NP_NA_U8 = 1,
    NP_NA_I8 = 2,
    NP_NA_F32 = 3,
};

struct np_na_buffer {
    const char *name;
    uint8_t *addr;
    uint32_t len;               // bytes
    enum np_na_dtype dtype;
    float scale;                // quantized types: real = scale * (q - zero_point)
    int32_t zero_point;
    uint8_t per_channel;        // 1: per-channel quantization (not supported for outputs)
    uint16_t mem_ndims;
    const uint32_t *mem_shape;  // layout in memory, e.g. {1, H, W, C}
};

// runtime + network init; 0 on success
int np_na_init(void);
int np_na_num_inputs(void);
int np_na_num_outputs(void);
// 0 on success
int np_na_input(int i, struct np_na_buffer *b);
int np_na_output(int i, struct np_na_buffer *b);

// run the next step of the inference: 0 waiting for the NPU, 1 call again, 2 done
int np_na_step(void);
// back to the first epoch, for the next inference
void np_na_reset(void);

#ifdef __cplusplus
}
#endif
