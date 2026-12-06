// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_VideoEncoder.h"

#if NP_VENC_ENABLED && NP_SWH264_ENABLED
#error "NP_VENC_ENABLED and NP_SWH264_ENABLED: choose one H.264 encoder"
#endif

#if !NP_VENC_ENABLED && !NP_SWH264_ENABLED

const char *NP_VideoEncoder::backend_name()
{
    return "none";
}

bool NP_VideoEncoder::init(const Config &cfg)
{
    _cfg = cfg;
    _ready = false;
    return false;
}

bool NP_VideoEncoder::encode(const NP_HAL::ImageView &img, uint8_t *out, size_t out_max, size_t &len,
                             bool &keyframe)
{
    (void)img;
    (void)out;
    (void)out_max;
    len = 0;
    keyframe = false;
    return false;
}

#endif

#if NP_VENC_ENABLED && CONFIG_HAL_BOARD == HAL_BOARD_N6
#include <NP_HAL_N6/venc.h>

const char *NP_VideoEncoder::backend_name()
{
    return "VENC";
}

bool NP_VideoEncoder::init(const Config &cfg)
{
    _cfg = cfg;
    _frame = 0;
    _ready = HALN6::venc_init({cfg.width, cfg.height, cfg.fps, cfg.bitrate, cfg.gop});
    return _ready;
}

bool NP_VideoEncoder::encode(const NP_HAL::ImageView &img, uint8_t *out, size_t out_max, size_t &len,
                             bool &keyframe)
{
    len = 0;
    keyframe = false;
    if (!_ready || !HALN6::venc_encode(img, out, out_max, len, keyframe)) {
        return false;
    }
    _frame++;
    return true;
}

#elif NP_VENC_ENABLED
#error "NP_VENC_ENABLED needs the STM32N6 VENC"
#endif

#if NP_SWH264_ENABLED
/*
  Software encoder (SITL): minih264, Baseline profile, CAVLC, one slice per
  frame, P frames between IDR frames, frame-level rate control. Its key
  frames carry SPS + PPS, like the VENC output.
 */
#include <minih264e.h>

#include <stdlib.h>
#include <string.h>

const char *NP_VideoEncoder::backend_name()
{
    return "minih264";
}

bool NP_VideoEncoder::init(const Config &cfg)
{
    _cfg = cfg;
    _frame = 0;
    _ready = false;
    if (cfg.width == 0 || cfg.height == 0 || cfg.width % 16 != 0 || cfg.height % 16 != 0 || cfg.fps == 0) {
        return false;
    }

    H264E_create_param_t par;
    memset(&par, 0, sizeof(par));
    par.width = cfg.width;
    par.height = cfg.height;
    par.gop = cfg.gop;
    par.vbv_size_bytes = int(cfg.bitrate / 8U);     // one second of stream; sets the level
    par.const_input_flag = 0;                       // the input buffer is ours, it may be scratch
    par.temporal_denoise_flag = 0;

    int persist_size = 0, scratch_size = 0;
    if (H264E_sizeof(&par, &persist_size, &scratch_size) != H264E_STATUS_SUCCESS) {
        return false;
    }
    const size_t pixels = size_t(cfg.width) * cfg.height;
    _persist = malloc(size_t(persist_size));
    _scratch = malloc(size_t(scratch_size));
    _yuv = static_cast<uint8_t *>(malloc(pixels * 3U / 2U));
    if (_persist == nullptr || _scratch == nullptr || _yuv == nullptr ||
        H264E_init(static_cast<H264E_persist_t *>(_persist), &par) != H264E_STATUS_SUCCESS) {
        free(_persist);
        free(_scratch);
        free(_yuv);
        _persist = _scratch = nullptr;
        _yuv = nullptr;
        return false;
    }
    _ready = true;
    return true;
}

// RGB -> I420, BT.601 limited range (what a decoder assumes without VUI),
// chroma from the 2x2 average
static void rgb_to_i420(const NP_HAL::ImageView &img, uint8_t *y_plane, uint8_t *u_plane, uint8_t *v_plane)
{
    const bool rgb565 = img.format == NP_HAL::PixelFormat::RGB565;
    const uint32_t w = img.width, h = img.height;
    for (uint32_t y = 0; y < h; y += 2) {
        for (uint32_t x = 0; x < w; x += 2) {
            int32_t rs = 0, gs = 0, bs = 0;
            for (uint32_t dy = 0; dy < 2; dy++) {
                const uint8_t *row = img.data + (y + dy) * img.stride;
                for (uint32_t dx = 0; dx < 2; dx++) {
                    int32_t r, g, b;
                    if (rgb565) {
                        const uint16_t p = uint16_t(row[(x + dx) * 2] | (row[(x + dx) * 2 + 1] << 8));
                        r = ((p >> 11) & 0x1F) * 255 / 31;
                        g = ((p >> 5) & 0x3F) * 255 / 63;
                        b = (p & 0x1F) * 255 / 31;
                    } else {
                        const uint8_t *px = row + (x + dx) * 3;
                        r = px[0];
                        g = px[1];
                        b = px[2];
                    }
                    y_plane[(y + dy) * w + x + dx] = uint8_t(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
                    rs += r;
                    gs += g;
                    bs += b;
                }
            }
            rs = (rs + 2) >> 2;
            gs = (gs + 2) >> 2;
            bs = (bs + 2) >> 2;
            const uint32_t c = (y / 2) * (w / 2) + x / 2;
            u_plane[c] = uint8_t(((-38 * rs - 74 * gs + 112 * bs + 128) >> 8) + 128);
            v_plane[c] = uint8_t(((112 * rs - 94 * gs - 18 * bs + 128) >> 8) + 128);
        }
    }
}

// true if the Annex B stream holds an IDR slice (NAL type 5)
static bool has_idr(const uint8_t *p, size_t len)
{
    for (size_t i = 0; i + 3 < len; i++) {
        if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1 && (p[i + 3] & 0x1F) == 5) {
            return true;
        }
    }
    return false;
}

bool NP_VideoEncoder::encode(const NP_HAL::ImageView &img, uint8_t *out, size_t out_max, size_t &len,
                             bool &keyframe)
{
    len = 0;
    keyframe = false;
    if (!_ready || !img.valid() || img.width != _cfg.width || img.height != _cfg.height ||
        (img.format != NP_HAL::PixelFormat::RGB888 && img.format != NP_HAL::PixelFormat::RGB565)) {
        return false;
    }
    const size_t pixels = size_t(_cfg.width) * _cfg.height;
    uint8_t *y_plane = _yuv;
    uint8_t *u_plane = _yuv + pixels;
    uint8_t *v_plane = u_plane + pixels / 4U;
    rgb_to_i420(img, y_plane, u_plane, v_plane);

    H264E_io_yuv_t yuv;
    yuv.yuv[0] = y_plane;
    yuv.yuv[1] = u_plane;
    yuv.yuv[2] = v_plane;
    yuv.stride[0] = _cfg.width;
    yuv.stride[1] = _cfg.width / 2;
    yuv.stride[2] = _cfg.width / 2;

    H264E_run_param_t run;
    memset(&run, 0, sizeof(run));
    run.frame_type = H264E_FRAME_TYPE_DEFAULT;      // IDR every gop frames
    run.encode_speed = H264E_SPEED_BALANCED;
    run.desired_frame_bytes = int(_cfg.bitrate / 8U / _cfg.fps);
    run.qp_min = 10;
    run.qp_max = 51;

    uint8_t *coded = nullptr;
    int coded_len = 0;
    if (H264E_encode(static_cast<H264E_persist_t *>(_persist), static_cast<H264E_scratch_t *>(_scratch),
                     &run, &yuv, &coded, &coded_len) != H264E_STATUS_SUCCESS ||
        coded_len <= 0 || size_t(coded_len) > out_max) {
        return false;
    }
    memcpy(out, coded, size_t(coded_len));
    len = size_t(coded_len);
    keyframe = has_idr(out, len);
    _frame++;
    return true;
}

#endif
