// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_NPU_Stub.h"

#if NP_NPU_STUB_ENABLED

static constexpr uint16_t GRID = 7;

bool NP_NPU_Stub::init()
{
    _out_info = {NP_NPU_DType::F32, OUTPUT_ELEMS, 1.0f, 0};
    return _io.out_elements == OUTPUT_ELEMS && _io.in_width >= GRID && _io.in_height >= GRID;
}

bool NP_NPU_Stub::start(const uint8_t *in)
{
    const uint8_t bpp = NP_HAL::bytes_per_pixel(_io.in_format);
    const uint32_t cw = _io.in_width / GRID;
    const uint32_t ch = _io.in_height / GRID;
    const uint32_t row_bytes = cw * bpp;
    uint32_t best = 0;
    uint16_t bx = 0, by = 0;

    for (uint16_t gy = 0; gy < GRID; gy++) {
        for (uint16_t gx = 0; gx < GRID; gx++) {
            uint32_t sum = 0;
            for (uint32_t y = gy * ch; y < (gy + 1) * ch; y++) {
                const uint8_t *row = in + (y * _io.in_width + gx * cw) * bpp;
                for (uint32_t i = 0; i < row_bytes; i++) {
                    sum += row[i];
                }
            }
            if (sum > best) {
                best = sum;
                bx = gx;
                by = gy;
            }
        }
    }

    _out[0] = 1.0f;                                         // one detection
    _out[1] = 0.0f;                                         // class
    _out[2] = float(best) / float(cw * ch * bpp) / 255.0f;  // score = mean brightness
    _out[3] = (bx + 0.5f) / GRID;
    _out[4] = (by + 0.5f) / GRID;
    _out[5] = 1.0f / GRID;
    _out[6] = 1.0f / GRID;
    return true;
}

#endif
