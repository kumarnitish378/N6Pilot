// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_FrameLink.h"
#include <string.h>

namespace NP_FrameLink {

static constexpr uint32_t STALE_WINDOW = 16;    // ids this far behind are late packets

static inline void put16(uint8_t *p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
static inline void put32(uint8_t *p, uint32_t v) { put16(p, uint16_t(v)); put16(p + 2, uint16_t(v >> 16)); }
static inline uint16_t get16(const uint8_t *p) { return uint16_t(p[0] | (p[1] << 8)); }
static inline uint32_t get32(const uint8_t *p) { return uint32_t(get16(p)) | (uint32_t(get16(p + 2)) << 16); }

uint8_t bytes_per_element(Format f)
{
    switch (f) {
    case Format::RGB888: return 3;
    case Format::RGB565: return 2;
    case Format::GRAY8:  return 1;
    case Format::F32:    return 4;
    }
    return 0;
}

Format from_pixel_format(NP_HAL::PixelFormat f)
{
    switch (f) {
    case NP_HAL::PixelFormat::RGB565: return Format::RGB565;
    case NP_HAL::PixelFormat::GRAY8:  return Format::GRAY8;
    default:                          return Format::RGB888;
    }
}

NP_HAL::PixelFormat to_pixel_format(Format f)
{
    switch (f) {
    case Format::RGB888: return NP_HAL::PixelFormat::RGB888;
    case Format::RGB565: return NP_HAL::PixelFormat::RGB565;
    case Format::GRAY8:  return NP_HAL::PixelFormat::GRAY8;
    default:             return NP_HAL::PixelFormat::NONE;
    }
}

void Header::encode(uint8_t *b) const
{
    put32(b + 0, MAGIC);
    put32(b + 4, frame_id);
    put16(b + 8, chunk_idx);
    put16(b + 10, chunk_count);
    put16(b + 12, width);
    put16(b + 14, height);
    b[16] = uint8_t(format);
    b[17] = 0;
    put16(b + 18, payload_len);
    put32(b + 20, total_len);
}

bool Header::decode(const uint8_t *b, size_t len)
{
    if (len < HEADER_SIZE || get32(b) != MAGIC) {
        return false;
    }
    frame_id = get32(b + 4);
    chunk_idx = get16(b + 8);
    chunk_count = get16(b + 10);
    width = get16(b + 12);
    height = get16(b + 14);
    format = Format(b[16]);
    payload_len = get16(b + 18);
    total_len = get32(b + 20);
    const uint8_t bpe = bytes_per_element(format);
    return chunk_count != 0 && chunk_count <= MAX_CHUNKS && chunk_idx < chunk_count &&
           payload_len <= MAX_PAYLOAD && len >= HEADER_SIZE + payload_len &&
           bpe != 0 && total_len == uint32_t(width) * height * bpe &&
           uint32_t(chunk_idx) * MAX_PAYLOAD + payload_len <= total_len;
}

bool send(NP_HAL::UDPSocket &sock, const NP_HAL::UDPSocket::Address &dst, uint32_t frame_id,
          uint16_t width, uint16_t height, Format format, const uint8_t *data, uint32_t len)
{
    const uint32_t count = (len + MAX_PAYLOAD - 1) / MAX_PAYLOAD;
    if (count == 0 || count > MAX_CHUNKS) {
        return false;
    }
    uint8_t pkt[PACKET_SIZE];
    Header h {frame_id, 0, uint16_t(count), width, height, format, 0, len};
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t off = i * MAX_PAYLOAD;
        const uint32_t n = len - off < MAX_PAYLOAD ? len - off : MAX_PAYLOAD;
        h.chunk_idx = uint16_t(i);
        h.payload_len = uint16_t(n);
        h.encode(pkt);
        memcpy(pkt + HEADER_SIZE, data + off, n);
        if (sock.sendto(pkt, HEADER_SIZE + n, dst) < 0) {
            return false;
        }
    }
    return true;
}

bool Reassembler::is_stale(uint32_t id) const
{
    if (_active && uint32_t(_cur.frame_id - id) - 1U < STALE_WINDOW) {
        return true;    // older than the frame being assembled
    }
    if (_any_done && uint32_t(_done_id - id) < STALE_WINDOW) {
        return true;    // already delivered, or older
    }
    return false;
}

bool Reassembler::feed(const uint8_t *pkt, size_t len, const NP_HAL::UDPSocket::Address &from)
{
    Header h;
    if (!h.decode(pkt, len) || h.total_len > _cap) {
        return false;
    }
    if (!_active || h.frame_id != _cur.frame_id) {
        if (is_stale(h.frame_id)) {
            return false;
        }
        if (_active) {
            _dropped++;         // previous frame never completed
        }
        memset(_got, 0, sizeof(_got));
        _active = true;
        _cur = h;
        _have = 0;
        _cur_peer = from;
    }
    const uint8_t bit = uint8_t(1U << (h.chunk_idx & 7U));
    if (_got[h.chunk_idx >> 3] & bit) {
        return false;           // duplicate
    }
    _got[h.chunk_idx >> 3] |= bit;
    memcpy(_buf + uint32_t(h.chunk_idx) * MAX_PAYLOAD, pkt + HEADER_SIZE, h.payload_len);
    if (++_have < _cur.chunk_count) {
        return false;
    }
    _active = false;
    _any_done = true;
    _done = _cur;
    _done_id = _cur.frame_id;
    _done_peer = _cur_peer;
    return true;
}

} // namespace NP_FrameLink
