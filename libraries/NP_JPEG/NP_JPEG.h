// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_JPEG: baseline JPEG encoder (YCbCr 4:2:0, standard Huffman tables).

      NP_JPEG jpeg;
      jpeg.init();                         // hardware codec where there is one
      NP_JPEG::Result r;
      if (jpeg.encode(image, 75, buf, sizeof(buf), r)) {
          send(buf, r.len);                // complete JFIF file
      }

  Backends:
    software   portable C++, every board (SITL, fallback)
    hardware   STM32N6 JPEG codec fed by GPDMA (libraries/NP_HAL_N6/jpeg_hw.cpp)

  Result also tells where the entropy-coded scan starts and the quantization
  tables used, which is what an RTP/JPEG (RFC 2435) payloader needs.
 */
#pragma once

#include <NP_Common/NP_Common.h>
#include <NP_HAL/NP_HAL.h>

#ifndef NP_JPEG_HW_ENABLED
#define NP_JPEG_HW_ENABLED (CONFIG_HAL_BOARD == HAL_BOARD_N6)
#endif

class NP_JPEG {
public:
    NP_JPEG() = default;
    CLASS_NO_COPY(NP_JPEG);

    struct Result {
        size_t len;             // whole file
        size_t scan_offset;     // first byte of entropy-coded data
        size_t scan_len;        // up to (not including) the EOI marker
        uint16_t width, height;
        uint8_t qtable[2][64];  // luma, chroma; zigzag order, as in the DQT segment
    };

    // use_hw: try the hardware codec first (falls back to software)
    void init(bool use_hw = true);
    const char *backend_name() const;

    // RGB888 / RGB565 / GRAY8 image -> JFIF in out. quality 1..100.
    bool encode(const NP_HAL::ImageView &img, uint8_t quality, uint8_t *out, size_t out_max, Result &res);

    // software encoder only (tests, comparisons)
    static bool encode_soft(const NP_HAL::ImageView &img, uint8_t quality, uint8_t *out, size_t out_max,
                            Result &res);

    // standard tables scaled for quality, natural (row-major) order
    static void quant_tables(uint8_t quality, uint8_t luma[64], uint8_t chroma[64]);
    // natural index of zigzag position i
    static const uint8_t zigzag[64];

    // standard Huffman codes: table 0 DC luma, 1 AC luma, 2 DC chroma, 3 AC chroma
    static void huff_codes(uint8_t table, uint16_t code[256], uint8_t size[256]);

    // JFIF headers (SOI .. SOS) for the given tables; returns bytes written
    static size_t write_headers(uint8_t *out, size_t out_max, uint16_t w, uint16_t h,
                                const uint8_t luma_q[64], const uint8_t chroma_q[64]);

private:
    bool _hw;
};
