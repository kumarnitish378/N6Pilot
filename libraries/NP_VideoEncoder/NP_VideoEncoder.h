// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_VideoEncoder: H.264 encoding.

  On the STM32N6 the VENC hardware block does the work, through the
  VeriSilicon H1 encoder library (BSD-3, fetched by
  Tools/scripts/get_venc.py, enabled with ./waf configure --enable-venc).
  In SITL the software encoder minih264 (CC0, fetched by
  Tools/scripts/get_minih264.py, enabled with --enable-swh264) produces the
  same kind of stream, so the RTP path and the viewers can be tested on a PC.
  Without either, available() is false and applications fall back to JPEG.

      NP_VideoEncoder enc;
      if (enc.init({640, 480, 30, 2000000, 30})) {
          enc.encode(frame, out, sizeof(out), len, key);  // Annex B access unit
      }
 */
#pragma once

#include <NP_Common/NP_Common.h>
#include <NP_HAL/NP_HAL.h>

#ifndef NP_VENC_ENABLED
#define NP_VENC_ENABLED 0
#endif
#ifndef NP_SWH264_ENABLED
#define NP_SWH264_ENABLED 0
#endif

class NP_VideoEncoder {
public:
    NP_VideoEncoder() = default;
    CLASS_NO_COPY(NP_VideoEncoder);

    struct Config {
        uint16_t width, height;     // multiples of 16
        uint8_t fps;
        uint32_t bitrate;           // bit/s
        uint16_t gop;               // frames between IDR frames
    };

    static bool available() { return NP_VENC_ENABLED != 0 || NP_SWH264_ENABLED != 0; }
    static const char *backend_name();
    bool init(const Config &cfg);
    // img: RGB565 / RGB888 frame of the configured size. out: Annex B (start
    // codes), SPS/PPS before every IDR frame
    bool encode(const NP_HAL::ImageView &img, uint8_t *out, size_t out_max, size_t &len, bool &keyframe);

private:
    Config _cfg;
    bool _ready;
    uint32_t _frame;
#if NP_SWH264_ENABLED
    void *_persist;             // minih264 state
    void *_scratch;
    uint8_t *_yuv;              // I420 input picture
#endif
};
