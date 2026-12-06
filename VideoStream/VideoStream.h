// SPDX-License-Identifier: GPL-3.0-or-later
/*
  VideoStream: camera -> encoder -> RTP over UDP (Ethernet on the board).

    JPEG    hardware JPEG codec on the STM32N6 (software in SITL), RTP/JPEG
            (RFC 2435): ffplay, VLC, GStreamer or Tools/vision/rtp_viewer.py
    H.264   VENC on the STM32N6 when built with --enable-venc, minih264 in
            SITL with --enable-swh264; RTP/H.264 (RFC 6184)

  The camera writes each frame, already scaled to the stream size, into the
  encoder's input buffer (DCMIPP pipe 2 on the board, DMA2D / software
  otherwise), so the CPU only runs the encoder set-up and the packetizer.

  SITL:
    ./build/sitl/bin/videostream --camera=testpattern --stream-to=127.0.0.1:5600
    python Tools/vision/rtp_viewer.py --port 5600
  H.264 in SITL: ./waf configure --board sitl --enable-swh264, then --codec=h264
  Options: --camera=udp|testpattern|dcmipp  --codec=jpeg|h264  --quality=N
           --fps=N  --bitrate=KBIT_S  --gop=N  --stream-to=IP:PORT  --max-frames=N
           --record=PATH

  Recording: --record=/video.h264 (or .mjpeg) also writes the encoded
  stream to the SD card (SITL: ./sdcard/, or --sd-image=FILE): raw H.264
  Annex B, or JPEG frames back to back. ffplay plays both
  (ffplay -f mjpeg video.mjpeg). On the board the option comes from
  hwdef.dat: define VIDEOSTREAM_RECORD "/video.h264".
 */
#pragma once

#include <NP_HAL/NP_HAL.h>
#include <NP_Camera/NP_Camera.h>
#include <NP_JPEG/NP_JPEG.h>
#include <NP_RTP/NP_RTP.h>
#include <NP_VideoEncoder/NP_VideoEncoder.h>
#include <NP_Filesystem/NP_Filesystem.h>

#include "config.h"

class VideoStream : public NP_HAL::HAL::Callbacks {
public:
    void setup() override;
    void loop() override;

private:
    void print_help() const;
    void update_stats(uint32_t encoded_bytes, uint64_t encode_us);
    void start_recording(const char *path, uint32_t fps);
    void record(const uint8_t *data, size_t len);
    void stop_recording();

    NP_Camera camera;
    NP_JPEG jpeg;
    NP_VideoEncoder h264;
    NP_RTP rtp;

    bool ready;
    bool use_h264;
    uint8_t quality;
    uint32_t frame_interval_us;
    uint64_t next_frame_us;
    uint32_t max_frames;
    uint32_t frames;

    int record_fd = -1;
    uint32_t record_sync_every;     // frames between syncs (~2 s)
    uint64_t record_bytes;

    struct {
        uint32_t window_start_ms;
        uint64_t bytes;
        uint64_t encode_us;
    } stats;
};
