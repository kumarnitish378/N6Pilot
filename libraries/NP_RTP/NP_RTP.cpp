// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_RTP.h"

#include <NP_Math/NP_Math.h>

#include <stdio.h>
#include <string.h>

static constexpr uint8_t PT_JPEG = 26, PT_H264 = 96;
static constexpr size_t RTP_HDR = 12;

bool NP_RTP::init(NP_HAL::UDPSocket *sock, const NP_HAL::UDPSocket::Address &dst, Codec codec)
{
    _sock = sock;
    _dst = dst;
    _codec = codec;
    _seq = uint16_t(NP_HAL::micros64());
    _ssrc = 0x4E360000U ^ uint32_t(NP_HAL::micros64());
    _packets = _bytes = 0;
    return sock != nullptr;
}

void NP_RTP::header(uint8_t *p, bool marker, uint32_t ts)
{
    p[0] = 0x80;                                    // version 2
    p[1] = uint8_t((marker ? 0x80 : 0) | (_codec == Codec::JPEG ? PT_JPEG : PT_H264));
    p[2] = uint8_t(_seq >> 8);
    p[3] = uint8_t(_seq);
    _seq++;
    p[4] = uint8_t(ts >> 24); p[5] = uint8_t(ts >> 16); p[6] = uint8_t(ts >> 8); p[7] = uint8_t(ts);
    p[8] = uint8_t(_ssrc >> 24); p[9] = uint8_t(_ssrc >> 16); p[10] = uint8_t(_ssrc >> 8); p[11] = uint8_t(_ssrc);
}

bool NP_RTP::send(const uint8_t *p, size_t len)
{
    if (_sock == nullptr || _sock->sendto(p, len, _dst) != int32_t(len)) {
        return false;
    }
    _packets++;
    _bytes += uint32_t(len);
    return true;
}

// ---------------------------------------------------------------- RFC 2435 ----

bool NP_RTP::send_jpeg(const uint8_t *file, const NP_JPEG::Result &res, uint32_t ts)
{
    if (_codec != Codec::JPEG || res.width > 2040 || res.height > 2040) {
        return false;
    }
    const uint8_t *scan = file + res.scan_offset;
    size_t offset = 0;
    while (offset < res.scan_len) {
        uint8_t *p = _pkt;
        size_t room = sizeof(_pkt) - RTP_HDR - 8;
        uint8_t *jh = p + RTP_HDR;
        jh[0] = 0;                                  // type-specific
        jh[1] = uint8_t(offset >> 16);
        jh[2] = uint8_t(offset >> 8);
        jh[3] = uint8_t(offset);
        jh[4] = 1;                                  // type 1: 4:2:0
        jh[5] = 255;                                // Q >= 128: tables in the first packet
        jh[6] = uint8_t(res.width / 8U);
        jh[7] = uint8_t(res.height / 8U);
        uint8_t *d = jh + 8;
        if (offset == 0) {
            d[0] = 0;                               // MBZ
            d[1] = 0;                               // 8-bit tables
            d[2] = 0;
            d[3] = 128;                             // length
            memcpy(d + 4, res.qtable[0], 64);
            memcpy(d + 68, res.qtable[1], 64);
            d += 132;
            room -= 132;
        }
        const size_t n = MIN(room, res.scan_len - offset);
        memcpy(d, scan + offset, n);
        offset += n;
        header(p, offset >= res.scan_len, ts);
        if (!send(p, size_t(d + n - p))) {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------- RFC 6184 ----

bool NP_RTP::send_nal(const uint8_t *nal, size_t len, bool last, uint32_t ts)
{
    const size_t max = sizeof(_pkt) - RTP_HDR;
    if (len <= max) {
        header(_pkt, last, ts);
        memcpy(_pkt + RTP_HDR, nal, len);
        return send(_pkt, RTP_HDR + len);
    }
    // FU-A: indicator (F, NRI, type 28), header (S, E, type), fragments of the payload
    const uint8_t ind = uint8_t((nal[0] & 0xE0) | 28);
    const uint8_t type = uint8_t(nal[0] & 0x1F);
    size_t pos = 1;
    while (pos < len) {
        const size_t n = MIN(max - 2, len - pos);
        const bool first = pos == 1, end = pos + n >= len;
        header(_pkt, end && last, ts);
        _pkt[RTP_HDR] = ind;
        _pkt[RTP_HDR + 1] = uint8_t((first ? 0x80 : 0) | (end ? 0x40 : 0) | type);
        memcpy(_pkt + RTP_HDR + 2, nal + pos, n);
        if (!send(_pkt, RTP_HDR + 2 + n)) {
            return false;
        }
        pos += n;
    }
    return true;
}

// next start code (00 00 01 or 00 00 00 01) at or after i; len if none
static size_t find_start(const uint8_t *b, size_t len, size_t i, size_t &code_len)
{
    for (; i + 3 <= len; i++) {
        if (b[i] == 0 && b[i + 1] == 0) {
            if (b[i + 2] == 1) {
                code_len = 3;
                return i;
            }
            if (i + 4 <= len && b[i + 2] == 0 && b[i + 3] == 1) {
                code_len = 4;
                return i;
            }
        }
    }
    code_len = 0;
    return len;
}

bool NP_RTP::send_h264(const uint8_t *annexb, size_t len, uint32_t ts)
{
    if (_codec != Codec::H264) {
        return false;
    }
    size_t sc;
    size_t start = find_start(annexb, len, 0, sc);
    while (start < len) {
        const size_t nal = start + sc;
        size_t sc_next;
        const size_t next = find_start(annexb, len, nal, sc_next);
        size_t end = next;
        while (end > nal && annexb[end - 1] == 0) {
            end--;                                  // trailing zero bytes
        }
        if (end > nal && !send_nal(annexb + nal, end - nal, next >= len, ts)) {
            return false;
        }
        start = next;
        sc = sc_next;
    }
    return true;
}

// ---------------------------------------------------------------- SDP ----

size_t NP_RTP::sdp(char *buf, size_t len, uint16_t width, uint16_t height) const
{
    const uint32_t ip = _dst.ip;        // network byte order
    const uint8_t *o = reinterpret_cast<const uint8_t *>(&ip);
    int n;
    if (_codec == Codec::JPEG) {
        n = snprintf(buf, len,
                     "v=0\r\no=- 0 0 IN IP4 %u.%u.%u.%u\r\ns=N6Pilot\r\nc=IN IP4 %u.%u.%u.%u\r\nt=0 0\r\n"
                     "m=video %u RTP/AVP 26\r\na=framesize:26 %u-%u\r\n",
                     o[0], o[1], o[2], o[3], o[0], o[1], o[2], o[3], unsigned(_dst.port),
                     unsigned(width), unsigned(height));
    } else {
        n = snprintf(buf, len,
                     "v=0\r\no=- 0 0 IN IP4 %u.%u.%u.%u\r\ns=N6Pilot\r\nc=IN IP4 %u.%u.%u.%u\r\nt=0 0\r\n"
                     "m=video %u RTP/AVP 96\r\na=rtpmap:96 H264/90000\r\na=fmtp:96 packetization-mode=1\r\n",
                     o[0], o[1], o[2], o[3], o[0], o[1], o[2], o[3], unsigned(_dst.port));
    }
    return n > 0 && size_t(n) < len ? size_t(n) : 0;
}
