// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Host test of the STM32N6 H.264 driver (libraries/NP_HAL_N6/venc.cpp): the
  real driver and the real VeriSilicon encoder library, run on a PC against a
  model of the VENC registers. When the library starts a frame, the model
  writes a payload into the output buffer, sets the stream size and raises
  FRAME_READY, the way the hardware reports a finished frame.

  What it checks: the library accepts the driver's configuration; the stream
  headers (SPS/PPS: Constrained Baseline, size); buffer addresses and
  alignment handed to the hardware (input, output, reference, reconstructed);
  IDR spacing; status-bit handling in both interrupt-clear modes; memory pool
  sizes up to 1280x720; time-out when the hardware never finishes; rejection
  of a wrong hardware ID or a too-small hardware width.
  What it cannot check: the encoded picture itself (that needs the board).

    python Tools/tests/venc_host/run.py      (needs Tools/scripts/get_venc.py)
 */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <chrono>

#include "venc.cpp"     // the copy of the driver under test (statics visible)

volatile uint32_t mock_regs[1024];
MockRcc mock_rcc;
MockSyscfg mock_syscfg;

static bool fuse_w1c = false;        // HWCFGIrqClearSupport
static bool hw_dead = false;         // never completes
static uint32_t frames_run, rif_master = 99, rif_reg = 99, rif_bit = 99;
static uint32_t cleaned_bytes;

struct Snapshot { uint32_t r[128]; };
static Snapshot last;

static uint32_t field(const uint32_t *r, uint32_t off, uint32_t mask, int lsb) { return (r[off / 4] & mask) >> lsb; }

namespace HALN6 {
void rif_master_secure(uint32_t m) { rif_master = m; }
void rif_slave_secure(uint32_t reg, uint32_t bit) { rif_reg = reg; rif_bit = bit; }
void dcache_clean(const void *, size_t len) { cleaned_bytes += len; }
}

static auto t0 = std::chrono::steady_clock::now();
uint32_t NP_HAL::millis()
{
    return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
}
void NP_HAL::Console::printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}
// "hardware": runs while the driver polls
void NP_HAL::Scheduler::delay_microseconds(uint32_t)
{
    if (hw_dead || !(mock_regs[0x38 / 4] & 1U)) {
        return;
    }
    for (int i = 0; i < 128; i++) last.r[i] = mock_regs[i];
    const uint32_t out = mock_regs[0x14 / 4];
    const uint32_t n = 1000 + frames_run * 8;           // bytes written by "hardware"
    memset(reinterpret_cast<void *>(uintptr_t(out)), 0xA5, n);
    mock_regs[0x60 / 4] = n * 8;                        // stream size, bits
    mock_regs[0x38 / 4] &= ~1U;
    mock_regs[0x04 / 4] |= 0x4U | 0x1U;                 // FRAME_READY | IRQ
    frames_run++;
}
// register writes: reg 1 status bits are write-1-to-clear when the fuse says so
static uint32_t status_writes;
void venc_host_write(uint32_t offset, uint32_t val)
{
    if (offset == 4) {
        status_writes++;
        const uint32_t status_bits = 0xFFDU;            // all but IRQ disable (bit 1)
        if (fuse_w1c) {
            const uint32_t cur = mock_regs[1];
            mock_regs[1] = (cur & status_bits & ~val) | (val & ~status_bits);
            return;
        }
    }
    mock_regs[offset / 4] = val;
}

static NP_HAL::Console con;
static NP_HAL::Scheduler sch;
static NP_HAL::HAL hal{&con, &sch};
const NP_HAL::HAL &NP_HAL::get_HAL() { return hal; }

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static bool in_range(uint32_t a, const void *base, size_t size)
{
    const uintptr_t b = uintptr_t(base);
    return a >= b && a < b + size;
}

static void reset_mock(uint32_t cfg63)
{
    memset((void *)mock_regs, 0, sizeof(mock_regs));
    mock_regs[0] = 0x48312000;                       // H1 id
    mock_regs[63] = cfg63;
    mock_regs[0x4A0 / 4] = fuse_w1c ? HWCFGIrqClearSupport : 0;
    frames_run = 0;
}

static void run(uint16_t w, uint16_t h, uint8_t fps, uint32_t br, uint16_t gop, NP_HAL::PixelFormat fmt, int frames,
                const char *tag)
{
    static uint8_t img[1280 * 720 * 3];
    for (size_t i = 0; i < sizeof(img); i++) img[i] = uint8_t(i * 7);
    printf("--- %s: %ux%u %u fps %u bit/s gop %u %s, fuse W1C %d\n", tag, w, h, fps, br, gop,
           fmt == NP_HAL::PixelFormat::RGB565 ? "RGB565" : "RGB888", fuse_w1c);
    const bool ok = HALN6::venc_init({w, h, fps, br, gop});
    CHECK(ok, "venc_init");
    if (!ok) return;
    printf("init: hw pool %u of %u bytes (%u blocks), sw pool %u of %u, headers %u bytes\n", unsigned(hw_used),
           unsigned(sizeof(hw_pool)), unsigned(hw_blocks), unsigned(sw_used), unsigned(sizeof(sw_pool)),
           unsigned(HALN6::headers_len));
    CHECK(mock_rcc.BUSENSR == (1u << 12) && mock_syscfg.VENCRAMCR == 0, "APB5 bus / VENCRAM");
    CHECK(HALN6::headers_len > 8 && HALN6::headers[4] == 0x27 && HALN6::headers[5] == 66,
          "headers: no Baseline SPS first");
    CHECK(rif_master == 12 && rif_reg == 3 && rif_bit == 1, "RIF %u %u/%u", rif_master, rif_reg, rif_bit);
    static uint8_t out[600 * 1024];
    int keys = 0;
    for (int i = 0; i < frames; i++) {
        size_t len = 0;
        bool key = false;
        const NP_HAL::ImageView v = NP_HAL::ImageView::make(img, w, h, fmt);
        const bool e = HALN6::venc_encode(v, out, sizeof(out), len, key);
        CHECK(e, "encode frame %d", i);
        if (!e) return;
        keys += key;
        CHECK(key == (i % gop == 0), "frame %d keyframe %d", i, key);
        // start code + NAL type from the library's own header writing
        const size_t hdr = key ? HALN6::headers_len : 0;
        // the slice itself is written by the hardware (junk from the mock)
        CHECK(len == hdr + 1000 + 8 * (frames_run - 1), "frame %d: %u bytes", i, unsigned(len));
        CHECK(!key || memcmp(out, HALN6::headers, hdr) == 0, "frame %d: headers", i);
        const uint32_t *r = last.r;
        const uint32_t inlum = r[0x2c / 4], incb = r[0x30 / 4], strm = r[0x14 / 4];
        const uint32_t ref = r[0x1c / 4], rec = r[0x24 / 4];
        if (fmt == NP_HAL::PixelFormat::RGB888) {
            CHECK(inlum == uint32_t(uintptr_t(yuv_buf)), "input luma %08x", inlum);
            CHECK(incb == uint32_t(uintptr_t(yuv_buf)) + uint32_t(w) * h, "input chroma %08x", incb);
        } else {
            CHECK(inlum == uint32_t(uintptr_t(img)), "input rgb %08x", inlum);
        }
        CHECK(in_range(strm, stream_buf, sizeof(stream_buf)), "stream base %08x", strm);
        CHECK(in_range(rec, hw_pool, sizeof(hw_pool)) && (rec & 7) == 0, "recon %08x", rec);
        CHECK(key || ref != rec, "frame %d: reference and recon share %08x", i, ref);
        CHECK(key || (in_range(ref, hw_pool, sizeof(hw_pool)) && (ref & 7) == 0), "ref %08x", ref);
        if (i < 3 || i == frames - 1) {
            printf("frame %2d: %s %6u bytes | in %08x/%08x fmt %u swap %08x | strm %08x ref %08x rec %08x | mode %u\n", i,
                   key ? "IDR" : "P  ", unsigned(len), inlum, incb, field(r, 0x3c, 0x3c, 2), r[0x08 / 4], strm, ref,
                   rec, field(r, 0x38, 0x6, 1));
        }
    }
    printf("%d frames, %d keyframes, %u frames run by the mock\n", frames, keys, frames_run);
}

int main()
{
    printf("hw_pool %p yuv_buf %p stream_buf %p\n", (void *)hw_pool, (void *)yuv_buf, (void *)stream_buf);
    if (uintptr_t(hw_pool) > 0xFFFFFFF0u) {
        printf("buffers above 4 GB: link with a low image base\n");
        return 2;
    }
    const uint32_t cfg = 2048u | (1u << 27) | (1u << 28) | (1u << 25) | (2u << 12);
    reset_mock(cfg);
    mock_syscfg.VENCRAMCR = 1;
    run(640, 480, 15, 2000000, 30, NP_HAL::PixelFormat::RGB888, 35, "VideoStream default");
    fuse_w1c = true;
    reset_mock(cfg);
    run(640, 480, 10, 500000, 10, NP_HAL::PixelFormat::RGB888, 12, "W1C IRQ clear");
    fuse_w1c = false;
    reset_mock(cfg);
    run(640, 480, 30, 2000000, 30, NP_HAL::PixelFormat::RGB565, 5, "RGB565 input");
    reset_mock(cfg);
    run(1280, 720, 30, 4000000, 30, NP_HAL::PixelFormat::RGB888, 3, "720p max size");
    // switching input format after the stream started
    reset_mock(cfg);
    run(640, 480, 15, 2000000, 30, NP_HAL::PixelFormat::RGB888, 2, "switch A");
    {
        static uint8_t img[640 * 480 * 2];
        size_t len; bool key;
        const bool e = HALN6::venc_encode(NP_HAL::ImageView::make(img, 640, 480, NP_HAL::PixelFormat::RGB565), img,
                                          sizeof(img), len, key);
        printf("RGB888 -> RGB565 mid-stream: %s\n", e ? "ok" : "refused");
    }
    // hardware that never finishes: must time out, not hang
    reset_mock(cfg);
    HALN6::venc_init({640, 480, 15, 2000000, 30});
    hw_dead = true;
    {
        static uint8_t img[640 * 480 * 3], out[300000];
        size_t len; bool key;
        const uint32_t t = NP_HAL::millis();
        const bool e = HALN6::venc_encode(NP_HAL::ImageView::make(img, 640, 480, NP_HAL::PixelFormat::RGB888), out,
                                          sizeof(out), len, key);
        printf("dead hardware: %s after %u ms\n", e ? "ok?!" : "error", unsigned(NP_HAL::millis() - t));
        CHECK(!e, "dead hardware returned ok");
    }
    hw_dead = false;
    // width the hardware does not support
    reset_mock(640u | (1u << 27));
    CHECK(!HALN6::venc_init({1280, 720, 30, 2000000, 30}), "1280 wide accepted with max width 640");
    // a wrong id
    reset_mock(cfg);
    mock_regs[0] = 0x12340000;
    CHECK(!HALN6::venc_init({640, 480, 15, 2000000, 30}), "wrong id accepted");
    printf("%s (%d failures)\n", fails ? "FAILED" : "ALL OK", fails);
    return fails ? 1 : 0;
}
