// SPDX-License-Identifier: GPL-3.0-or-later
/*
  STM32N6 JPEG codec, encoder only, fed and drained by GPDMA1 (requests
  JPEG_RX = input FIFO, JPEG_TX = output FIFO). Used by NP_JPEG. UNTESTED on
  hardware.

  The codec takes MCUs (4:2:0: four 8x8 Y blocks, one Cb, one Cr), so the
  CPU converts the image first; the codec writes only the entropy-coded
  data, NP_JPEG adds the headers.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <NP_HAL/NP_HAL.h>

#ifndef HAL_N6_JPEG_MAX_PIXELS
#define HAL_N6_JPEG_MAX_PIXELS (800U * 480U)     // MCU buffer in PSRAM: 1.5 bytes per pixel
#endif

namespace HALN6 {

// Huffman encoder tables in the codec's memory layout (NP_JPEG_HW builds them)
struct JpegHuffMem {
    uint32_t ac[2][88];
    uint32_t dc[2][8];
};
bool jpeg_hw_init(const JpegHuffMem &huff);
// lq / cq: quantization tables, natural order. scan_len: bytes written to out
bool jpeg_hw_encode(const NP_HAL::ImageView &img, const uint8_t lq[64], const uint8_t cq[64],
                    uint8_t *out, size_t out_max, size_t &scan_len);

} // namespace HALN6
