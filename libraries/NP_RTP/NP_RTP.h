// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_RTP: RTP video over UDP.

    JPEG    RFC 2435, type 1 (4:2:0), quantization tables in-band (Q = 255),
            payload type 26, 90 kHz clock
    H.264   RFC 6184, single NAL units and FU-A fragments (packetization
            mode 1), payload type 96

      NP_RTP rtp;
      rtp.init(hal.net->udp_socket(), dst, NP_RTP::Codec::JPEG);
      rtp.send_jpeg(file, result, timestamp_90khz);
      rtp.sdp(text, sizeof(text));        // for VLC / ffplay / GStreamer
 */
#pragma once

#include <NP_Common/NP_Common.h>
#include <NP_HAL/NP_HAL.h>
#include <NP_JPEG/NP_JPEG.h>

#ifndef NP_RTP_MTU
#define NP_RTP_MTU 1400             // UDP payload per packet
#endif

class NP_RTP {
public:
    enum class Codec : uint8_t { JPEG = 0, H264 = 1 };

    NP_RTP() = default;
    CLASS_NO_COPY(NP_RTP);

    bool init(NP_HAL::UDPSocket *sock, const NP_HAL::UDPSocket::Address &dst, Codec codec);

    // one JPEG frame, as produced by NP_JPEG (file + Result); false on a send error
    bool send_jpeg(const uint8_t *file, const NP_JPEG::Result &res, uint32_t ts90k);

    // one H.264 access unit in Annex B format (start codes); NAL units are
    // split on start codes and sent in order, the last one with the marker bit
    bool send_h264(const uint8_t *annexb, size_t len, uint32_t ts90k);

    // SDP describing the stream (receiver side: open with ffplay / VLC)
    size_t sdp(char *buf, size_t len, uint16_t width, uint16_t height) const;

    uint32_t packets() const { return _packets; }
    uint32_t bytes() const { return _bytes; }

    static uint32_t timestamp_90khz() { return uint32_t(NP_HAL::micros64() * 9U / 100U); }

private:
    void header(uint8_t *p, bool marker, uint32_t ts);
    bool send(const uint8_t *p, size_t len);
    bool send_nal(const uint8_t *nal, size_t len, bool last, uint32_t ts);

    NP_HAL::UDPSocket *_sock;
    NP_HAL::UDPSocket::Address _dst;
    Codec _codec;
    uint16_t _seq;
    uint32_t _ssrc;
    uint32_t _packets, _bytes;
    uint8_t _pkt[NP_RTP_MTU];
};
