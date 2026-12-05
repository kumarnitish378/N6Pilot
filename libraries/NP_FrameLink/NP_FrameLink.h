// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_FrameLink: images and tensors over UDP, split into datagrams.
  Used by the SITL camera, the UDP display and the SITL NPU. The same wire
  format is implemented in Tools/vision/n6proto.py.

  Chunk header (little-endian, 24 bytes):
    0 magic "N6FR" | 4 frame_id | 8 chunk_idx u16 | 10 chunk_count u16
   12 width u16 | 14 height u16 | 16 format u8 | 17 reserved
   18 payload_len u16 | 20 total_len u32 | 24 payload
  Chunk i carries bytes [i*MAX_PAYLOAD, ...) of the frame. A frame missing any
  chunk is dropped when the next frame starts - never waited for.
 */
#pragma once

#include <NP_HAL/NP_HAL.h>

namespace NP_FrameLink {

static constexpr uint32_t MAGIC = 0x5246364E;          // "N6FR"
static constexpr uint32_t HEADER_SIZE = 24;
static constexpr uint32_t MAX_PAYLOAD = 1400;
static constexpr uint32_t MAX_CHUNKS = 1024;
static constexpr uint32_t PACKET_SIZE = HEADER_SIZE + MAX_PAYLOAD;

enum class Format : uint8_t {
    RGB888 = 1,
    RGB565 = 2,
    GRAY8  = 3,
    F32    = 4,     // float32 tensor: width = element count, height = 1
};

uint8_t bytes_per_element(Format f);
Format from_pixel_format(NP_HAL::PixelFormat f);
NP_HAL::PixelFormat to_pixel_format(Format f);

struct Header {
    uint32_t frame_id;
    uint16_t chunk_idx;
    uint16_t chunk_count;
    uint16_t width;
    uint16_t height;
    Format   format;
    uint16_t payload_len;
    uint32_t total_len;

    void encode(uint8_t *buf) const;
    bool decode(const uint8_t *buf, size_t len);
};

// send `len` bytes as one frame
bool send(NP_HAL::UDPSocket &sock, const NP_HAL::UDPSocket::Address &dst, uint32_t frame_id,
          uint16_t width, uint16_t height, Format format, const uint8_t *data, uint32_t len);

class Reassembler {
public:
    Reassembler(uint8_t *buffer, uint32_t capacity) : _buf(buffer), _cap(capacity) {}

    // feed one datagram; true when it completed a frame
    bool feed(const uint8_t *pkt, size_t len, const NP_HAL::UDPSocket::Address &from);

    // completed frame (valid after feed() returned true)
    uint32_t frame_id() const { return _done_id; }
    uint16_t width() const { return _done.width; }
    uint16_t height() const { return _done.height; }
    Format format() const { return _done.format; }
    uint32_t length() const { return _done.total_len; }
    const NP_HAL::UDPSocket::Address &peer() const { return _done_peer; }
    uint32_t dropped() const { return _dropped; }

private:
    bool is_stale(uint32_t id) const;

    uint8_t *_buf;
    uint32_t _cap;
    uint8_t _got[MAX_CHUNKS / 8] {};
    bool _active = false;
    bool _any_done = false;
    Header _cur {};
    uint16_t _have = 0;
    NP_HAL::UDPSocket::Address _cur_peer {};
    Header _done {};
    uint32_t _done_id = 0;
    NP_HAL::UDPSocket::Address _done_peer {};
    uint32_t _dropped = 0;
};

} // namespace NP_FrameLink
