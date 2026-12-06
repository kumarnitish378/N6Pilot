// SPDX-License-Identifier: GPL-3.0-or-later
#include "VideoStream.h"

#include <NP_Math/NP_Math.h>

#include <stdlib.h>
#include <string.h>

const NP_HAL::HAL& hal = NP_HAL::get_HAL();

// camera output = encoder input, RGB888 at the stream size
static uint8_t frame_buf[VIDEOSTREAM_WIDTH * VIDEOSTREAM_HEIGHT * 3] HAL_EXT_RAM_SECTION NP_ALIGNED(HAL_CACHE_LINE_SIZE);
static uint8_t encoded[VIDEOSTREAM_MAX_FRAME_BYTES] HAL_EXT_RAM_SECTION NP_ALIGNED(HAL_CACHE_LINE_SIZE);

static_assert(VIDEOSTREAM_WIDTH % 16 == 0 && VIDEOSTREAM_HEIGHT % 16 == 0, "stream size: multiples of 16");

void VideoStream::print_help() const
{
    hal.console->printf(
        "VideoStream options:\n"
        "  --camera=udp|testpattern|dcmipp  --codec=jpeg|h264  --quality=1..100  --fps=N\n"
        "  --bitrate=KBIT_S  --gop=N (H.264: target bitrate, frames between IDR frames)\n"
        "  --stream-to=IP:PORT  --max-frames=N\n"
        "  --record=PATH (also write the stream to the SD card, e.g. /video.h264)\n");
}

static bool parse_ip_port(const char *s, NP_HAL::UDPSocket::Address &a)
{
    char ip[16];
    const char *colon = strchr(s, ':');
    const size_t n = colon ? size_t(colon - s) : strlen(s);
    if (n >= sizeof(ip)) {
        return false;
    }
    memcpy(ip, s, n);
    ip[n] = '\0';
    return NP_HAL::UDPSocket::parse_address(ip, colon ? uint16_t(atoi(colon + 1)) : VIDEOSTREAM_PORT, a);
}

void VideoStream::setup()
{
    hal.console->printf("N6Pilot VideoStream on %s\n", HAL_BOARD_NAME);
    if (hal.util->get_option("help") != nullptr) {
        print_help();
        exit(0);
    }

    const char *opt = hal.util->get_option("camera");
    const NP_Camera::Type cam_type = opt ? NP_Camera::type_from_name(opt) : NP_Camera::default_type();
    const NP_HAL::ImageView input = NP_HAL::ImageView::make(frame_buf, VIDEOSTREAM_WIDTH, VIDEOSTREAM_HEIGHT,
                                                            NP_HAL::PixelFormat::RGB888);
    if (!camera.init(cam_type, input)) {
        hal.console->printf("ERROR: camera init failed\n");
        return;
    }

    opt = hal.util->get_option("fps");
    const uint32_t fps = constrain_value<uint32_t>(opt ? uint32_t(atoi(opt)) : VIDEOSTREAM_FPS, 1U, 120U);
    frame_interval_us = 1000000U / fps;

    opt = hal.util->get_option("codec");
    use_h264 = opt != nullptr && strcmp(opt, "h264") == 0;
    opt = hal.util->get_option("bitrate");
    const uint32_t kbps = opt ? uint32_t(atoi(opt)) : VIDEOSTREAM_H264_KBPS;
    opt = hal.util->get_option("gop");
    const uint32_t gop = opt ? uint32_t(atoi(opt)) : VIDEOSTREAM_H264_GOP;
    if (use_h264 && (kbps < 64U || kbps > 50000U || gop > 1000U)) {
        hal.console->printf("ERROR: --bitrate=64..50000 (kbit/s), --gop=0..1000\n");
        print_help();
        exit(1);
    }
    if (use_h264 && !h264.init({VIDEOSTREAM_WIDTH, VIDEOSTREAM_HEIGHT, uint8_t(fps), kbps * 1000U, uint16_t(gop)})) {
        hal.console->printf("H.264 encoder not in this build (--enable-venc on the board, --enable-swh264 in SITL), using JPEG\n");
        use_h264 = false;
    }
    if (!use_h264) {
        jpeg.init();
    }
    opt = hal.util->get_option("quality");
    quality = uint8_t(opt ? atoi(opt) : VIDEOSTREAM_JPEG_QUALITY);
    opt = hal.util->get_option("max-frames");
    max_frames = opt ? uint32_t(atoi(opt)) : 0;

    NP_HAL::UDPSocket::Address dst;
    opt = hal.util->get_option("stream-to");
    if (!parse_ip_port(opt ? opt : VIDEOSTREAM_DEST, dst)) {
        hal.console->printf("ERROR: bad --stream-to address\n");
        return;
    }
    if (hal.net == nullptr || !rtp.init(hal.net->udp_socket(), dst,
                                        use_h264 ? NP_RTP::Codec::H264 : NP_RTP::Codec::JPEG)) {
        hal.console->printf("ERROR: no network socket\n");
        return;
    }

    char sdp[320];
    if (rtp.sdp(sdp, sizeof(sdp), VIDEOSTREAM_WIDTH, VIDEOSTREAM_HEIGHT) > 0) {
        hal.console->printf("--- SDP (save as stream.sdp, open with ffplay / VLC) ---\n%s---\n", sdp);
    }
    hal.console->printf("streaming %ux%u %s (%s) at %u fps from camera=%s\n",
                        unsigned(VIDEOSTREAM_WIDTH), unsigned(VIDEOSTREAM_HEIGHT),
                        use_h264 ? "H.264" : "JPEG", use_h264 ? NP_VideoEncoder::backend_name() : jpeg.backend_name(),
                        unsigned(fps), camera.name());
    opt = hal.util->get_option("record");
    if (opt == nullptr) {
        opt = VIDEOSTREAM_RECORD;
    }
    if (opt[0] != 0) {
        start_recording(opt, fps);
    }
    stats.window_start_ms = NP_HAL::millis();
    next_frame_us = NP_HAL::micros64();
    ready = true;
}

void VideoStream::start_recording(const char *path, uint32_t fps)
{
    NP_Filesystem &fs = NP_Filesystem::get();
    if (!fs.mount()) {
        hal.console->printf("record: no SD card (%s)\n", fs.status());
        return;
    }
    // the folder first, if the path has one
    char dir[NP_Filesystem::MAX_PATH];
    const char *slash = strrchr(path, '/');
    if (slash != nullptr && slash != path && size_t(slash - path) < sizeof(dir)) {
        memcpy(dir, path, size_t(slash - path));
        dir[slash - path] = 0;
        fs.mkdir(dir);
    }
    record_fd = fs.open(path, NP_Filesystem::FS_WRITE | NP_Filesystem::FS_CREATE | NP_Filesystem::FS_TRUNCATE);
    if (record_fd < 0) {
        hal.console->printf("record: cannot create %s\n", path);
        return;
    }
    record_sync_every = 2U * fps;
    record_bytes = 0;
    hal.console->printf("recording %s to %s (%s)\n", use_h264 ? "H.264" : "MJPEG", path, fs.status());
}

void VideoStream::record(const uint8_t *data, size_t len)
{
    if (record_fd < 0) {
        return;
    }
    NP_Filesystem &fs = NP_Filesystem::get();
    if (fs.write(record_fd, data, uint32_t(len)) != int32_t(len) ||
        (frames % record_sync_every == 0 && !fs.sync(record_fd))) {
        hal.console->printf("record: write failed (card full or removed?), recording stopped\n");
        stop_recording();
        return;
    }
    record_bytes += len;
}

void VideoStream::stop_recording()
{
    if (record_fd < 0) {
        return;
    }
    NP_Filesystem::get().close(record_fd);
    record_fd = -1;
    hal.console->printf("record: %lu KiB written\n", (unsigned long)(record_bytes / 1024U));
}

void VideoStream::loop()
{
    if (!ready) {
        hal.scheduler->delay(1000);
        return;
    }
    // frame pacing: the camera may deliver faster than the stream rate
    const uint64_t now = NP_HAL::micros64();
    if (now < next_frame_us) {
        hal.scheduler->delay_microseconds(uint32_t(MIN<uint64_t>(next_frame_us - now, 20000)));
        return;
    }
    next_frame_us = MAX<uint64_t>(next_frame_us + frame_interval_us, now);

    NP_Camera::Frame frame;
    if (!camera.get_frame(frame, 200)) {
        return;
    }
    const NP_HAL::ImageView img = NP_HAL::ImageView::make(frame_buf, VIDEOSTREAM_WIDTH, VIDEOSTREAM_HEIGHT,
                                                          NP_HAL::PixelFormat::RGB888);
    const uint32_t ts = NP_RTP::timestamp_90khz();
    const uint64_t t0 = NP_HAL::micros64();
    bool ok;
    size_t bytes = 0;
    if (use_h264) {
        bool key;
        ok = h264.encode(img, encoded, sizeof(encoded), bytes, key) && rtp.send_h264(encoded, bytes, ts);
    } else {
        NP_JPEG::Result res;
        ok = jpeg.encode(img, quality, encoded, sizeof(encoded), res);
        bytes = ok ? res.len : 0;
        ok = ok && rtp.send_jpeg(encoded, res, ts);
    }
    const uint64_t t1 = NP_HAL::micros64();
    camera.release();
    if (!ok) {
        hal.console->printf("frame %u: encode/send failed\n", unsigned(frame.frame_id));
        return;
    }
    frames++;
    record(encoded, bytes);
    update_stats(uint32_t(bytes), t1 - t0);
    if (max_frames != 0 && frames >= max_frames) {
        stop_recording();
        hal.console->printf("done: %u frames, %u packets\n", unsigned(frames), unsigned(rtp.packets()));
        exit(0);
    }
}

void VideoStream::update_stats(uint32_t encoded_bytes, uint64_t encode_us)
{
    stats.bytes += encoded_bytes;
    stats.encode_us += encode_us;
    if (frames % VIDEOSTREAM_STATS_EVERY != 0) {
        return;
    }
    const uint32_t now = NP_HAL::millis();
    const float secs = float(MAX<uint32_t>(now - stats.window_start_ms, 1U)) * 0.001f;
    hal.console->printf("frames=%u fps=%.1f | %.1f KB/frame %.0f kbit/s | encode+send %.2f ms | dropped=%u\n",
                        unsigned(frames), double(VIDEOSTREAM_STATS_EVERY / secs),
                        double(stats.bytes / 1024.0f / VIDEOSTREAM_STATS_EVERY),
                        double(stats.bytes * 8.0f / 1000.0f / secs),
                        double(stats.encode_us / 1000.0f / VIDEOSTREAM_STATS_EVERY),
                        unsigned(camera.dropped()));
    stats = {};
    stats.window_start_ms = now;
}

static VideoStream videostream;

NP_HAL_MAIN_CALLBACKS(&videostream);
