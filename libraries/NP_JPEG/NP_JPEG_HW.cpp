// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_JPEG_HW.h"

#if NP_JPEG_HW_ENABLED

#include <NP_HAL_N6/jpeg_hw.h>

/*
  Encoder Huffman memory: one 16-bit entry per symbol, (length - 1) << 8 |
  low 8 bits of the code, two entries per word. AC symbols are indexed
  run * 10 + size - 1, EOB at 160, ZRL at 161; the words after the table
  hold fixed values.
 */
static void ac_mem(uint8_t table, uint32_t mem[88])
{
    uint16_t code[256];
    uint8_t size[256];
    NP_JPEG::huff_codes(table, code, size);
    uint16_t entry[162] = {};
    for (uint16_t sym = 0; sym < 256; sym++) {
        if (size[sym] == 0) {
            continue;
        }
        uint16_t i;
        if (sym == 0x00) {
            i = 160;
        } else if (sym == 0xF0) {
            i = 161;
        } else {
            i = uint16_t((sym >> 4) * 10U + (sym & 0x0FU) - 1U);
        }
        if (i < 162) {
            entry[i] = uint16_t(((size[sym] - 1U) & 0xFU) << 8 | (code[sym] & 0xFFU));
        }
    }
    for (uint8_t w = 0; w < 81; w++) {
        mem[w] = entry[2 * w] | (uint32_t(entry[2 * w + 1]) << 16);
    }
    mem[81] = mem[82] = mem[83] = 0x0FFF0FFFU;
    mem[84] = 0x0FD10FD0U;
    mem[85] = 0x0FD30FD2U;
    mem[86] = 0x0FD50FD4U;
    mem[87] = 0x0FD70FD6U;
}

static void dc_mem(uint8_t table, uint32_t mem[8])
{
    uint16_t code[256];
    uint8_t size[256];
    NP_JPEG::huff_codes(table, code, size);
    for (uint8_t w = 0; w < 6; w++) {
        const uint16_t lo = uint16_t(((size[2 * w] - 1U) & 0xFU) << 8 | (code[2 * w] & 0xFFU));
        const uint16_t hi = uint16_t(((size[2 * w + 1] - 1U) & 0xFU) << 8 | (code[2 * w + 1] & 0xFFU));
        mem[w] = lo | (uint32_t(hi) << 16);
    }
    mem[6] = mem[7] = 0x0FFF0FFFU;
}

bool NP_JPEG_HW::init()
{
    static HALN6::JpegHuffMem huff;
    ac_mem(1, huff.ac[0]);
    ac_mem(3, huff.ac[1]);
    dc_mem(0, huff.dc[0]);
    dc_mem(2, huff.dc[1]);
    return HALN6::jpeg_hw_init(huff);
}

bool NP_JPEG_HW::encode(const NP_HAL::ImageView &img, uint8_t quality, uint8_t *out, size_t out_max,
                        NP_JPEG::Result &res)
{
    uint8_t lq[64], cq[64];
    NP_JPEG::quant_tables(quality, lq, cq);
    // the codec writes the entropy-coded data only; the headers are ours
    const size_t hdr = NP_JPEG::write_headers(out, out_max, img.width, img.height, lq, cq);
    if (hdr == 0 || out_max < hdr + 2U) {
        return false;
    }
    size_t scan = 0;
    if (!HALN6::jpeg_hw_encode(img, lq, cq, out + hdr, out_max - hdr - 2U, scan)) {
        return false;
    }
    out[hdr + scan] = 0xFF;
    out[hdr + scan + 1] = 0xD9;
    res.len = hdr + scan + 2;
    res.scan_offset = hdr;
    res.scan_len = scan;
    res.width = img.width;
    res.height = img.height;
    for (uint8_t i = 0; i < 64; i++) {
        res.qtable[0][i] = lq[NP_JPEG::zigzag[i]];
        res.qtable[1][i] = cq[NP_JPEG::zigzag[i]];
    }
    return true;
}

#endif
