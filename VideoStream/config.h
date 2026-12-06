// SPDX-License-Identifier: GPL-3.0-or-later
// VideoStream build-time defaults; override with ./waf configure --define NAME=VALUE
#pragma once

#include <NP_HAL/NP_HAL_Boards.h>

// encoded frame size (the camera scales into it)
#ifndef VIDEOSTREAM_WIDTH
#define VIDEOSTREAM_WIDTH 640
#endif
#ifndef VIDEOSTREAM_HEIGHT
#define VIDEOSTREAM_HEIGHT 480
#endif
// where the RTP stream goes unless --stream-to is given
#ifndef VIDEOSTREAM_DEST
#define VIDEOSTREAM_DEST "127.0.0.1"
#endif
#ifndef VIDEOSTREAM_PORT
#define VIDEOSTREAM_PORT 5600
#endif
#ifndef VIDEOSTREAM_JPEG_QUALITY
#define VIDEOSTREAM_JPEG_QUALITY 70
#endif
// H.264 target bitrate (kbit/s) and frames between IDR frames (--bitrate, --gop)
#ifndef VIDEOSTREAM_H264_KBPS
#define VIDEOSTREAM_H264_KBPS 2000
#endif
#ifndef VIDEOSTREAM_H264_GOP
#define VIDEOSTREAM_H264_GOP 30
#endif
#ifndef VIDEOSTREAM_FPS
#define VIDEOSTREAM_FPS 15
#endif
// largest encoded frame
#ifndef VIDEOSTREAM_MAX_FRAME_BYTES
#define VIDEOSTREAM_MAX_FRAME_BYTES (256U * 1024U)
#endif
#ifndef VIDEOSTREAM_STATS_EVERY
#define VIDEOSTREAM_STATS_EVERY 50
#endif
// file on the SD card the stream is also written to (--record=PATH); "" = none
#ifndef VIDEOSTREAM_RECORD
#define VIDEOSTREAM_RECORD ""
#endif
