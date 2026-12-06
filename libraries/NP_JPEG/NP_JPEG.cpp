// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Baseline JPEG encoder, software path. ITU-T T.81: tables from Annex K,
  float forward DCT after Arai, Agui and Nakajima with the output scaling
  folded into the quantizer.
 */
#include "NP_JPEG.h"
#include "NP_JPEG_HW.h"

#include <math.h>
#include <new>
#include <string.h>

using NP_HAL::ImageView;
using NP_HAL::PixelFormat;

const uint8_t NP_JPEG::zigzag[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

// Annex K.1, natural order
static const uint8_t std_luma_q[64] = {
    16, 11, 10, 16, 24, 40, 51, 61,   12, 12, 14, 19, 26, 58, 60, 55,
    14, 13, 16, 24, 40, 57, 69, 56,   14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68,109,103, 77,   24, 35, 55, 64, 81,104,113, 92,
    49, 64, 78, 87,103,121,120,101,   72, 92, 95, 98,112,100,103, 99,
};
static const uint8_t std_chroma_q[64] = {
    17, 18, 24, 47, 99, 99, 99, 99,   18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99,   47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,   99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,   99, 99, 99, 99, 99, 99, 99, 99,
};

// Annex K.3: code counts per length 1..16, then symbols
struct HuffSpec {
    uint8_t bits[16];
    const uint8_t *vals;
    uint8_t nvals;
};
static const uint8_t dc_vals[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
static const uint8_t ac_luma_vals[162] = {
    0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
    0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
    0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
    0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
    0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
    0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
    0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
    0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
    0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa,
};
static const uint8_t ac_chroma_vals[162] = {
    0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,
    0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,
    0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,
    0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,
    0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,
    0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,
    0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,
    0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,
    0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,
    0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa,
};
static const HuffSpec huff_dc_luma   = { {0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0}, dc_vals, 12 };
static const HuffSpec huff_dc_chroma = { {0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0}, dc_vals, 12 };
static const HuffSpec huff_ac_luma   = { {0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7d}, ac_luma_vals, 162 };
static const HuffSpec huff_ac_chroma = { {0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,0x77}, ac_chroma_vals, 162 };

void NP_JPEG::quant_tables(uint8_t quality, uint8_t luma[64], uint8_t chroma[64])
{
    const uint32_t q = quality < 1 ? 1 : (quality > 100 ? 100 : quality);
    const uint32_t scale = q < 50 ? 5000U / q : 200U - 2U * q;
    for (uint8_t i = 0; i < 64; i++) {
        const uint32_t l = (std_luma_q[i] * scale + 50U) / 100U;
        const uint32_t c = (std_chroma_q[i] * scale + 50U) / 100U;
        luma[i] = uint8_t(l < 1 ? 1 : (l > 255 ? 255 : l));
        chroma[i] = uint8_t(c < 1 ? 1 : (c > 255 ? 255 : c));
    }
}

// ---------------------------------------------------------------- headers ----

namespace {

class ByteOut {
public:
    ByteOut(uint8_t *buf, size_t max) : _buf(buf), _max(max), _len(0), _ok(true) {}
    void u8(uint8_t v) {
        if (_len < _max) {
            _buf[_len++] = v;
        } else {
            _ok = false;
        }
    }
    void u16(uint16_t v) { u8(uint8_t(v >> 8)); u8(uint8_t(v)); }
    void bytes(const uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) { u8(p[i]); } }
    size_t len() const { return _len; }
    bool ok() const { return _ok; }
    uint8_t *ptr() { return _buf + _len; }
private:
    uint8_t *_buf;
    size_t _max, _len;
    bool _ok;
};

void put_dht(ByteOut &o, uint8_t cls_id, const HuffSpec &h)
{
    o.u8(cls_id);
    o.bytes(h.bits, 16);
    o.bytes(h.vals, h.nvals);
}

} // namespace

size_t NP_JPEG::write_headers(uint8_t *out, size_t out_max, uint16_t w, uint16_t h,
                              const uint8_t luma_q[64], const uint8_t chroma_q[64])
{
    ByteOut o(out, out_max);
    o.u16(0xFFD8);                                  // SOI
    // APP0 JFIF 1.1, no thumbnail
    static const uint8_t app0[] = { 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0 };
    o.u16(0xFFE0);
    o.u16(2 + sizeof(app0));
    o.bytes(app0, sizeof(app0));
    // DQT: two 8-bit tables, zigzag order
    o.u16(0xFFDB);
    o.u16(2 + 2 * 65);
    o.u8(0x00);
    for (uint8_t i = 0; i < 64; i++) {
        o.u8(luma_q[zigzag[i]]);
    }
    o.u8(0x01);
    for (uint8_t i = 0; i < 64; i++) {
        o.u8(chroma_q[zigzag[i]]);
    }
    // SOF0: 8 bit, 3 components, Y 2x2, Cb/Cr 1x1
    o.u16(0xFFC0);
    o.u16(17);
    o.u8(8);
    o.u16(h);
    o.u16(w);
    o.u8(3);
    o.u8(1); o.u8(0x22); o.u8(0);
    o.u8(2); o.u8(0x11); o.u8(1);
    o.u8(3); o.u8(0x11); o.u8(1);
    // DHT: the four standard tables
    o.u16(0xFFC4);
    o.u16(2 + 4 * 17 + 12 + 12 + 162 + 162);
    put_dht(o, 0x00, huff_dc_luma);
    put_dht(o, 0x10, huff_ac_luma);
    put_dht(o, 0x01, huff_dc_chroma);
    put_dht(o, 0x11, huff_ac_chroma);
    // SOS
    o.u16(0xFFDA);
    o.u16(12);
    o.u8(3);
    o.u8(1); o.u8(0x00);
    o.u8(2); o.u8(0x11);
    o.u8(3); o.u8(0x11);
    o.u8(0); o.u8(63); o.u8(0);
    return o.ok() ? o.len() : 0;
}

// ---------------------------------------------------------- entropy coder ----

namespace {

struct HuffCode {
    uint16_t code[256];
    uint8_t size[256];
};

void build_codes(const HuffSpec &h, HuffCode &c)
{
    memset(&c, 0, sizeof(c));
    uint16_t code = 0;
    uint8_t k = 0;
    for (uint8_t len = 1; len <= 16; len++) {
        for (uint8_t i = 0; i < h.bits[len - 1]; i++) {
            const uint8_t sym = h.vals[k++];
            c.code[sym] = code++;
            c.size[sym] = len;
        }
        code <<= 1;
    }
}

class BitWriter {
public:
    BitWriter(uint8_t *buf, size_t max) : _o(buf, max), _acc(0), _n(0) {}
    void put(uint32_t bits, uint8_t n) {
        _acc = (_acc << n) | (bits & ((1UL << n) - 1U));
        _n += n;
        while (_n >= 8) {
            const uint8_t b = uint8_t(_acc >> (_n - 8));
            _o.u8(b);
            if (b == 0xFF) {
                _o.u8(0);                   // byte stuffing
            }
            _n -= 8;
        }
    }
    void flush() {
        if (_n > 0) {
            put(0x7F, uint8_t(8 - _n));     // pad with ones
        }
    }
    ByteOut &out() { return _o; }
private:
    ByteOut _o;
    uint32_t _acc;
    uint8_t _n;
};

// value -> (category, bits)
inline uint8_t category(int32_t v, uint32_t &bits)
{
    uint32_t a = uint32_t(v < 0 ? -v : v);
    uint8_t n = 0;
    while (a) {
        n++;
        a >>= 1;
    }
    bits = uint32_t(v < 0 ? v - 1 : v) & ((1UL << n) - 1U);
    return n;
}

// in place, rows then columns (AAN)
void fdct8x8(float *d)
{
    for (int pass = 0; pass < 2; pass++) {
        const int step = pass == 0 ? 1 : 8;
        const int next = pass == 0 ? 8 : 1;
        for (int i = 0; i < 8; i++) {
            float *p = d + i * next;
            const float t0 = p[0 * step] + p[7 * step], t7 = p[0 * step] - p[7 * step];
            const float t1 = p[1 * step] + p[6 * step], t6 = p[1 * step] - p[6 * step];
            const float t2 = p[2 * step] + p[5 * step], t5 = p[2 * step] - p[5 * step];
            const float t3 = p[3 * step] + p[4 * step], t4 = p[3 * step] - p[4 * step];

            // even part
            float t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2;
            p[0 * step] = t10 + t11;
            p[4 * step] = t10 - t11;
            const float z1 = (t12 + t13) * 0.707106781f;
            p[2 * step] = t13 + z1;
            p[6 * step] = t13 - z1;

            // odd part
            t10 = t4 + t5;
            t11 = t5 + t6;
            t12 = t6 + t7;
            const float z5 = (t10 - t12) * 0.382683433f;
            const float z2 = 0.541196100f * t10 + z5;
            const float z4 = 1.306562965f * t12 + z5;
            const float z3 = t11 * 0.707106781f;
            const float z11 = t7 + z3, z13 = t7 - z3;
            p[5 * step] = z13 + z2;
            p[3 * step] = z13 - z2;
            p[1 * step] = z11 + z4;
            p[7 * step] = z11 - z4;
        }
    }
}

struct Encoder {
    BitWriter bw;
    HuffCode dc[2], ac[2];
    float fdtbl[2][64];
    int32_t last_dc[3];

    Encoder(uint8_t *buf, size_t max) : bw(buf, max), last_dc{0, 0, 0} {}

    void block(float *d, uint8_t comp)
    {
        const uint8_t t = comp == 0 ? 0 : 1;
        fdct8x8(d);
        int32_t q[64];
        for (uint8_t i = 0; i < 64; i++) {
            const uint8_t n = NP_JPEG::zigzag[i];
            q[i] = int32_t(lrintf(d[n] * fdtbl[t][n]));
        }
        // DC: difference to the previous block of the component
        uint32_t bits;
        const int32_t diff = q[0] - last_dc[comp];
        last_dc[comp] = q[0];
        uint8_t cat = category(diff, bits);
        bw.put(dc[t].code[cat], dc[t].size[cat]);
        if (cat) {
            bw.put(bits, cat);
        }
        // AC: run-length of zeros + category
        uint8_t last = 63;
        while (last > 0 && q[last] == 0) {
            last--;
        }
        uint8_t run = 0;
        for (uint8_t i = 1; i <= last; i++) {
            if (q[i] == 0) {
                run++;
                continue;
            }
            while (run >= 16) {
                bw.put(ac[t].code[0xF0], ac[t].size[0xF0]);         // ZRL
                run -= 16;
            }
            cat = category(q[i], bits);
            const uint8_t sym = uint8_t((run << 4) | cat);
            bw.put(ac[t].code[sym], ac[t].size[sym]);
            bw.put(bits, cat);
            run = 0;
        }
        if (last < 63) {
            bw.put(ac[t].code[0x00], ac[t].size[0x00]);             // EOB
        }
    }
};

// pixel (clamped to the image) -> R, G, B
inline void get_rgb(const ImageView &img, int32_t x, int32_t y, float &r, float &g, float &b)
{
    if (x >= int32_t(img.width)) { x = img.width - 1; }
    if (y >= int32_t(img.height)) { y = img.height - 1; }
    const uint8_t *row = img.data + uint32_t(y) * img.stride;
    switch (img.format) {
    case PixelFormat::RGB888: {
        const uint8_t *p = row + uint32_t(x) * 3U;
        r = p[0]; g = p[1]; b = p[2];
        break;
    }
    case PixelFormat::RGB565: {
        const uint16_t v = uint16_t(row[uint32_t(x) * 2U] | (row[uint32_t(x) * 2U + 1U] << 8));
        r = float(((v >> 11) & 0x1F) * 255U / 31U);
        g = float(((v >> 5) & 0x3F) * 255U / 63U);
        b = float((v & 0x1F) * 255U / 31U);
        break;
    }
    default:
        r = g = b = row[x];
        break;
    }
}

} // namespace

bool NP_JPEG::encode_soft(const ImageView &img, uint8_t quality, uint8_t *out, size_t out_max, Result &res)
{
    if (!img.valid() || out == nullptr) {
        return false;
    }
    uint8_t lq[64], cq[64];
    quant_tables(quality, lq, cq);
    const size_t hdr = write_headers(out, out_max, img.width, img.height, lq, cq);
    if (hdr == 0) {
        return false;
    }

    if (out_max < hdr + 2U) {
        return false;
    }
    // static: ~3 KB of tables, too much for small thread stacks (one encoder
    // at a time)
    alignas(Encoder) static uint8_t storage[sizeof(Encoder)];
    Encoder &e = *new (storage) Encoder(out + hdr, out_max - hdr - 2U);
    build_codes(huff_dc_luma, e.dc[0]);
    build_codes(huff_dc_chroma, e.dc[1]);
    build_codes(huff_ac_luma, e.ac[0]);
    build_codes(huff_ac_chroma, e.ac[1]);
    static const float aan[8] = { 1.0f, 1.387039845f, 1.306562965f, 1.175875602f,
                                  1.0f, 0.785694958f, 0.541196100f, 0.275899379f };
    for (uint8_t i = 0; i < 64; i++) {
        const float s = aan[i >> 3] * aan[i & 7] * 8.0f;
        e.fdtbl[0][i] = 1.0f / (lq[i] * s);
        e.fdtbl[1][i] = 1.0f / (cq[i] * s);
    }

    float y[4][64], cb[64], cr[64];
    for (int32_t my = 0; my < img.height; my += 16) {
        for (int32_t mx = 0; mx < img.width; mx += 16) {
            memset(cb, 0, sizeof(cb));
            memset(cr, 0, sizeof(cr));
            for (int32_t py = 0; py < 16; py++) {
                for (int32_t px = 0; px < 16; px++) {
                    float r, g, b;
                    get_rgb(img, mx + px, my + py, r, g, b);
                    const uint8_t blk = uint8_t(((py >> 3) << 1) | (px >> 3));
                    y[blk][((py & 7) << 3) | (px & 7)] = 0.299f * r + 0.587f * g + 0.114f * b - 128.0f;
                    const uint8_t ci = uint8_t(((py >> 1) << 3) | (px >> 1));
                    cb[ci] += 0.25f * (-0.168736f * r - 0.331264f * g + 0.5f * b);
                    cr[ci] += 0.25f * (0.5f * r - 0.418688f * g - 0.081312f * b);
                }
            }
            for (uint8_t i = 0; i < 4; i++) {
                e.block(y[i], 0);
            }
            e.block(cb, 1);
            e.block(cr, 2);
        }
    }
    e.bw.flush();
    if (!e.bw.out().ok()) {
        return false;
    }
    const size_t scan = e.bw.out().len();
    out[hdr + scan] = 0xFF;
    out[hdr + scan + 1] = 0xD9;                     // EOI
    res.len = hdr + scan + 2;
    res.scan_offset = hdr;
    res.scan_len = scan;
    res.width = img.width;
    res.height = img.height;
    for (uint8_t i = 0; i < 64; i++) {
        res.qtable[0][i] = lq[zigzag[i]];
        res.qtable[1][i] = cq[zigzag[i]];
    }
    return true;
}

void NP_JPEG::huff_codes(uint8_t table, uint16_t code[256], uint8_t size[256])
{
    static const HuffSpec *const specs[4] = { &huff_dc_luma, &huff_ac_luma, &huff_dc_chroma, &huff_ac_chroma };
    HuffCode c;
    build_codes(*specs[table & 3U], c);
    memcpy(code, c.code, sizeof(c.code));
    memcpy(size, c.size, sizeof(c.size));
}

// -------------------------------------------------------------- frontend ----

void NP_JPEG::init(bool use_hw)
{
    _hw = false;
#if NP_JPEG_HW_ENABLED
    _hw = use_hw && NP_JPEG_HW::init();
#else
    (void)use_hw;
#endif
}

const char *NP_JPEG::backend_name() const
{
    return _hw ? "hardware" : "software";
}

bool NP_JPEG::encode(const ImageView &img, uint8_t quality, uint8_t *out, size_t out_max, Result &res)
{
#if NP_JPEG_HW_ENABLED
    if (_hw && NP_JPEG_HW::encode(img, quality, out, out_max, res)) {
        return true;
    }
#endif
    return encode_soft(img, quality, out, out_max, res);
}
