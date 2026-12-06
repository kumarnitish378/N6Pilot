// SPDX-License-Identifier: GPL-3.0-or-later
/*
  STM32N6 VENC: H.264 encoding with the VeriSilicon H1 library
  (Tools/scripts/get_venc.py, ./waf configure --enable-venc). This file and
  venc.cpp are N6Pilot's own: the encoder wrapper and the library's hardware
  layer (EWL: registers, memory, completion), polled, no interrupt.
  UNTESTED on hardware.

  Memory: reference frames, stream buffer and the library's tables live in
  PSRAM in .ext_nocache (MPU: not cached), so neither the CPU nor the
  encoder needs cache maintenance for them. The input picture is converted
  by the CPU into a cached buffer, then cleaned to memory.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <NP_HAL/NP_HAL.h>

#ifndef HAL_N6_VENC_MAX_PIXELS
#define HAL_N6_VENC_MAX_PIXELS (1280U * 720U)
#endif
#ifndef HAL_N6_VENC_POOL_SIZE
#define HAL_N6_VENC_POOL_SIZE (4U * 1024U * 1024U)      // hardware buffers (reference frames, ...)
#endif
#ifndef HAL_N6_VENC_STREAM_SIZE
#define HAL_N6_VENC_STREAM_SIZE (512U * 1024U)          // one encoded frame
#endif

namespace HALN6 {

struct VencConfig {
    uint16_t width, height;     // multiples of 16
    uint8_t fps;
    uint32_t bitrate;           // bit/s
    uint16_t gop;               // frames between IDR frames
};

bool venc_init(const VencConfig &cfg);
// img: RGB888 (converted to NV12 by the CPU) or RGB565 (read by the
// encoder directly). out: Annex B access unit; SPS + PPS come before IDR frames
bool venc_encode(const NP_HAL::ImageView &img, uint8_t *out, size_t out_max, size_t &len, bool &keyframe);
void venc_release();

} // namespace HALN6
