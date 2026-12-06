// SPDX-License-Identifier: GPL-3.0-or-later
// STM32N6 VENC: H.264 encoder wrapper + the encoder library's hardware layer (EWL)
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6 && defined(NP_VENC_ENABLED) && NP_VENC_ENABLED

#include "venc.h"
#include "n6_regs.h"

#include <string.h>

#include "venc_prefix.h"

extern "C" {
#include "ewl.h"
#include "h264encapi.h"
}

static constexpr uint32_t RIF_MASTER_VENC = 12;     // RIF_MASTER_INDEX_VENC
static constexpr uint32_t HW_WAIT_TIMEOUT_MS = 1000;

// ---------------------------------------------------------------- memory ----

// hardware buffers: one bump pool, emptied when the last block is freed
static uint8_t hw_pool[HAL_N6_VENC_POOL_SIZE] HAL_EXT_NOCACHE_SECTION __attribute__((aligned(64)));
static uint32_t hw_used, hw_blocks;
// the encoded stream, written by the encoder
static uint8_t stream_buf[HAL_N6_VENC_STREAM_SIZE] HAL_EXT_NOCACHE_SECTION __attribute__((aligned(64)));
// the input picture (NV12), written by the CPU, cleaned before encoding
static uint8_t yuv_buf[HAL_N6_VENC_MAX_PIXELS * 3U / 2U] HAL_EXT_RAM_SECTION __attribute__((aligned(64)));

// the library's own structures (instance, temporary tables): cached PSRAM,
// a stack-like pool (the last block can be given back, everything goes when
// nothing is left)
static uint8_t sw_pool[512U * 1024U] HAL_EXT_RAM_SECTION __attribute__((aligned(32)));
static uint32_t sw_used, sw_blocks;

static void *sw_alloc(uint32_t n)
{
    const uint32_t need = ((n + 31U) & ~31U) + 32U;         // 32-byte header holds the size
    if (sw_used + need > sizeof(sw_pool)) {
        return nullptr;
    }
    uint8_t *p = sw_pool + sw_used;
    *reinterpret_cast<uint32_t *>(p) = need;
    sw_used += need;
    sw_blocks++;
    return p + 32;
}

static void sw_free(void *ptr)
{
    if (ptr == nullptr) {
        return;
    }
    uint8_t *p = static_cast<uint8_t *>(ptr) - 32;
    const uint32_t need = *reinterpret_cast<uint32_t *>(p);
    if (p + need == sw_pool + sw_used) {
        sw_used -= need;                                    // the last block: give it back
    }
    if (--sw_blocks == 0) {
        sw_used = 0;
    }
}

// ---------------------------------------------------------------- EWL ----

static volatile uint32_t *venc_reg(uint32_t offset)
{
    return reinterpret_cast<volatile uint32_t *>(VENC_BASE + offset);
}

struct EwlInstance {
    uint32_t client;
};
static EwlInstance ewl_instance;

extern "C" {

u32 (*pollInputLineBufTestFunc)(void) = nullptr;

u32 EWLReadAsicID(void)
{
    return *venc_reg(0);
}

EWLHwConfig_t EWLReadAsicConfig(void)
{
    EWLHwConfig_t c;
    memset(&c, 0, sizeof(c));
    const uint32_t v = *venc_reg(63U * 4U);             // synthesis configuration
    c.maxEncodedWidth = v & ((1U << 12) - 1U);        // 12 bits, as in ST's EWL
    c.h264Enabled = (v >> 27) & 1U;
    c.vp8Enabled = (v >> 26) & 1U;
    c.jpegEnabled = (v >> 25) & 1U;
    c.vsEnabled = (v >> 24) & 1U;
    c.rgbEnabled = (v >> 28) & 1U;
    c.searchAreaSmall = (v >> 29) & 1U;
    c.scalingEnabled = (v >> 30) & 1U;
    c.busType = (v >> 20) & 15U;
    c.synthesisLanguage = (v >> 16) & 15U;
    c.busWidth = (v >> 12) & 15U;
    const uint32_t f = *venc_reg(0x4A0);                // BASE_HWFuse2
    c.addr64Support = (f & HWCFGAddress64Bits) != 0;
    c.dnfSupport = (f & HWCFGDnfSupport) != 0;
    c.rfcSupport = (f & HWCFGRfcSupport) >> 28;
    c.enhanceSupport = (f & HWCFGQEnhanceSupport) != 0;
    c.instantSupport = (f & HWCFGInstantSupport) != 0;
    c.svctSupport = (f & HWCFGSvctSupport) != 0;
    c.inAxiIdSupport = (f & HWCFGAxiIdInSupport) != 0;
    c.irqEnhanceSupport = (f & HWCFGIrqClearSupport) != 0;
    c.inLoopbackSupport = (f & HWCFGInLoopbackSupport) != 0;
    return c;
}

const void *EWLInit(EWLInitParam_t *param)
{
    ewl_instance.client = param ? param->clientType : 0;
    return &ewl_instance;
}

i32 EWLRelease(const void *inst)
{
    (void)inst;
    return EWL_OK;
}

i32 EWLReserveHw(const void *inst)
{
    (void)inst;
    return EWL_OK;      // one encoder instance, one thread
}

void EWLReleaseHw(const void *inst)
{
    (void)inst;
}

i32 EWLMallocLinear(const void *inst, u32 size, EWLLinearMem_t *info)
{
    (void)inst;
    const uint32_t n = (size + 63U) & ~63U;
    if (hw_used + n > sizeof(hw_pool)) {
        info->virtualAddress = nullptr;
        info->busAddress = 0;
        info->size = 0;
        return EWL_ERROR;
    }
    uint8_t *p = hw_pool + hw_used;
    hw_used += n;
    hw_blocks++;
    info->virtualAddress = reinterpret_cast<u32 *>(p);
    info->busAddress = ptr_t(reinterpret_cast<uintptr_t>(p));
    info->size = n;
    return EWL_OK;
}

void EWLFreeLinear(const void *inst, EWLLinearMem_t *info)
{
    (void)inst;
    if (info == nullptr || info->virtualAddress == nullptr) {
        return;
    }
    info->virtualAddress = nullptr;
    if (hw_blocks > 0 && --hw_blocks == 0) {
        hw_used = 0;
    }
}

i32 EWLMallocRefFrm(const void *inst, u32 size, EWLLinearMem_t *info)
{
    return EWLMallocLinear(inst, size, info);
}

void EWLFreeRefFrm(const void *inst, EWLLinearMem_t *info)
{
    EWLFreeLinear(inst, info);
}

// hardware buffers are not cached: nothing to do
void EWLDCacheRangeFlush(const void *instance, EWLLinearMem_t *info)
{
    (void)instance;
    (void)info;
}

void EWLDCacheRangeRefresh(const void *instance, EWLLinearMem_t *info)
{
    (void)instance;
    (void)info;
}

void EWLWriteReg(const void *inst, u32 offset, u32 val)
{
    (void)inst;
#ifdef VENC_HOST_TEST
    venc_host_write(offset, val);       // Tools/tests/venc_host: register model
#else
    *venc_reg(offset) = val;
#endif
}

u32 EWLReadReg(const void *inst, u32 offset)
{
    (void)inst;
    return *venc_reg(offset);
}

void EWLWriteRegAll(const void *inst, const u32 *table, u32 size)
{
    for (u32 i = 0; i < size / 4U; i++) {
        EWLWriteReg(inst, i * 4U, table[i]);
    }
}

void EWLReadRegAll(const void *inst, u32 *table, u32 size)
{
    for (u32 i = 0; i < size / 4U; i++) {
        table[i] = EWLReadReg(inst, i * 4U);
    }
}

void EWLEnableHW(const void *inst, u32 offset, u32 val)
{
    __DSB();                    // every buffer write lands before the encoder starts
    EWLWriteReg(inst, offset, val);
}

void EWLDisableHW(const void *inst, u32 offset, u32 val)
{
    EWLWriteReg(inst, offset, val);
}

// polled. On completion the interrupt line and slice-ready bits are cleared
// here; the other status bits stay for the library to read (it clears them
// all when it starts the next frame).
i32 EWLWaitHwRdy(const void *inst, u32 *slicesReady)
{
    const bool w1c = (EWLReadReg(inst, 0x4A0U) & HWCFGIrqClearSupport) != 0U;
    const uint32_t start = NP_HAL::millis();
    for (;;) {
        const uint32_t status = EWLReadReg(inst, 4U);
        if ((status & ASIC_STATUS_ALL) != 0U) {
            const uint32_t clear = ASIC_STATUS_SLICE_READY | ASIC_IRQ_LINE;
            EWLWriteReg(inst, 4U, w1c ? clear : (status & ~clear));
            if (slicesReady != nullptr) {
                *slicesReady = (EWLReadReg(inst, 21U * 4U) >> 16) & 0xFFU;
            }
            return EWL_HW_WAIT_OK;
        }
        if (NP_HAL::millis() - start > HW_WAIT_TIMEOUT_MS) {
            return EWL_HW_WAIT_TIMEOUT;
        }
        NP_HAL::get_HAL().scheduler->delay_microseconds(200);
    }
}

i32 EWLGetInputLineBufferBase(const void *instance, EWLLinearMem_t *info)
{
    (void)instance;
    info->virtualAddress = nullptr;
    info->busAddress = 0;
    info->size = 0;
    return EWL_ERROR;           // input line buffer mode is not used
}

void *EWLmalloc(u32 n)
{
    return sw_alloc(n);
}

void *EWLcalloc(u32 n, u32 s)
{
    void *p = sw_alloc(n * s);
    if (p != nullptr) {
        memset(p, 0, n * s);
    }
    return p;
}

void EWLfree(void *p)
{
    sw_free(p);
}

void *EWLmemcpy(void *d, const void *s, u32 n)
{
    return memcpy(d, s, n);
}

void *EWLmemset(void *d, i32 c, u32 n)
{
    return memset(d, c, n);
}

int EWLmemcmp(const void *s1, const void *s2, u32 n)
{
    return memcmp(s1, s2, n);
}

void H264EncTrace(const char *msg)
{
    (void)msg;
}

} // extern "C"

// ---------------------------------------------------------------- encoder ----

namespace HALN6 {

static H264EncInst encoder;
static VencConfig config;
static uint32_t frame_count;
static uint8_t headers[128];        // SPS + PPS, repeated before every IDR frame
static size_t headers_len;
static H264EncPictureType input_type;

static void hw_power_up()
{
    // APB5 bus clock: ST's VENC driver turns it on explicitly (an erratum)
    RCC->BUSENSR = RCC_BUSENSR_APB5ENS_Msk;
    (void)RCC->BUSENR;
    // VENCRAM belongs to the encoder, not to the system (SYSCFG VENCRAMCR = 0)
    RCC->APB4ENSR2 = RCC_APB4ENSR2_SYSCFGENS_Msk;
    (void)RCC->APB4ENR2;
    SYSCFG->VENCRAMCR &= ~SYSCFG_VENCRAMCR_VENCRAM_EN_Msk;
    RCC->MEMENSR = RCC_MEMENSR_VENCRAMENS_Msk;
    RCC->APB5ENSR = RCC_APB5ENSR_VENCENS_Msk;
    (void)RCC->APB5ENR;
    RCC->APB5RSTSR = RCC_APB5RSTSR_VENCRSTS_Msk;
    (void)RCC->APB5RSTR;
    RCC->APB5RSTCR = RCC_APB5RSTCR_VENCRSTC_Msk;
    (void)RCC->APB5RSTR;
    rif_master_secure(RIF_MASTER_VENC);
    rif_slave_secure(3, 1);         // RIF_RISC_PERIPH_INDEX_VENC
}

static H264EncLevel level_for(uint32_t w, uint32_t h, uint32_t fps)
{
    const uint32_t mbs = (w / 16U) * (h / 16U);
    const uint32_t mbps = mbs * fps;
    if (mbs <= 1620U && mbps <= 40500U) {
        return H264ENC_LEVEL_3;
    }
    if (mbs <= 3600U && mbps <= 108000U) {
        return H264ENC_LEVEL_3_1;
    }
    return H264ENC_LEVEL_4;
}

void venc_release()
{
    if (encoder != nullptr) {
        H264EncRelease(encoder);
        encoder = nullptr;
    }
}

bool venc_init(const VencConfig &cfg)
{
    venc_release();
    if (cfg.width % 16U != 0 || cfg.height % 16U != 0 ||
        uint32_t(cfg.width) * cfg.height > HAL_N6_VENC_MAX_PIXELS || cfg.fps == 0) {
        return false;
    }
    config = cfg;
    hw_power_up();
    const uint32_t id = EWLReadAsicID();
    if ((id & 0xFFFF0000U) != 0x48310000U && (id & 0xFFFF0000U) != 0x6E650000U) {
        NP_HAL::get_HAL().console->printf("VENC: unexpected id 0x%08x\n", unsigned(id));
        return false;
    }

    H264EncConfig ec;
    memset(&ec, 0, sizeof(ec));
    ec.streamType = H264ENC_BYTE_STREAM;
    // reference and reconstructed frames in separate buffers: ST's frame-mode
    // setting (single buffer is what it uses with the camera line handshake)
    ec.viewMode = H264ENC_BASE_VIEW_DOUBLE_BUFFER;
    ec.level = level_for(cfg.width, cfg.height, cfg.fps);
    ec.width = cfg.width;
    ec.height = cfg.height;
    ec.frameRateNum = cfg.fps;
    ec.frameRateDenom = 1;
    ec.refFrameAmount = 1;
    if (H264EncInit(&ec, &encoder) != H264ENC_OK) {
        encoder = nullptr;
        return false;
    }

    H264EncCodingCtrl cc;
    H264EncGetCodingCtrl(encoder, &cc);
    cc.sliceSize = 0;               // one slice per frame
    cc.idrHeader = 0;               // SPS/PPS added here, before every IDR frame
    cc.enableCabac = 0;             // CAVLC: constrained baseline, plays everywhere
    cc.transform8x8Mode = 0;
    cc.videoFullRange = 1;          // the NV12 conversion below is full range
    if (H264EncSetCodingCtrl(encoder, &cc) != H264ENC_OK) {
        venc_release();
        return false;
    }

    H264EncRateCtrl rc;
    H264EncGetRateCtrl(encoder, &rc);
    rc.pictureRc = 1;
    rc.mbRc = 1;
    rc.pictureSkip = 0;
    rc.hrd = 0;
    rc.qpHdr = -1;                  // the rate control picks the first QP
    rc.qpMin = 10;
    rc.qpMax = 51;
    rc.bitPerSecond = cfg.bitrate;
    rc.gopLen = cfg.gop ? cfg.gop : 30;
    if (H264EncSetRateCtrl(encoder, &rc) != H264ENC_OK) {
        venc_release();
        return false;
    }
    input_type = H264EncPictureType(-1);     // set by the first frame

    // stream headers once; kept for every IDR frame
    H264EncIn in;
    H264EncOut out;
    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    in.pOutBuf = reinterpret_cast<u32 *>(stream_buf);
    in.busOutBuf = size_t(reinterpret_cast<uintptr_t>(stream_buf));
    in.outBufSize = sizeof(stream_buf);
    if (H264EncStrmStart(encoder, &in, &out) != H264ENC_OK || out.streamSize > sizeof(headers)) {
        venc_release();
        return false;
    }
    memcpy(headers, stream_buf, out.streamSize);
    headers_len = out.streamSize;
    frame_count = 0;
    return true;
}

static bool set_input(H264EncPictureType type)
{
    if (type == input_type) {
        return true;
    }
    H264EncPreProcessingCfg pp;
    H264EncGetPreProcessing(encoder, &pp);
    pp.origWidth = config.width;
    pp.origHeight = config.height;
    pp.xOffset = 0;
    pp.yOffset = 0;
    pp.inputType = type;
    pp.rotation = H264ENC_ROTATE_0;
    pp.colorConversion.type = H264ENC_RGBTOYUV_BT601;
    if (H264EncSetPreProcessing(encoder, &pp) != H264ENC_OK) {
        return false;
    }
    input_type = type;
    return true;
}

// RGB888 -> NV12 (BT.601 full range), 2x2 chroma average
static void rgb888_to_nv12(const NP_HAL::ImageView &img, uint8_t *y_plane, uint8_t *uv_plane)
{
    const uint32_t w = img.width, h = img.height;
    for (uint32_t y = 0; y < h; y += 2) {
        const uint8_t *r0 = img.data + y * img.stride;
        const uint8_t *r1 = r0 + img.stride;
        uint8_t *y0 = y_plane + y * w;
        uint8_t *y1 = y0 + w;
        uint8_t *uv = uv_plane + (y / 2U) * w;
        for (uint32_t x = 0; x < w; x += 2) {
            int32_t rs = 0, gs = 0, bs = 0;
            const uint8_t *px[4] = {r0 + x * 3U, r0 + x * 3U + 3U, r1 + x * 3U, r1 + x * 3U + 3U};
            uint8_t *py[4] = {y0 + x, y0 + x + 1U, y1 + x, y1 + x + 1U};
            for (int i = 0; i < 4; i++) {
                const int32_t r = px[i][0], g = px[i][1], b = px[i][2];
                *py[i] = uint8_t((77 * r + 150 * g + 29 * b + 128) >> 8);
                rs += r;
                gs += g;
                bs += b;
            }
            rs >>= 2;
            gs >>= 2;
            bs >>= 2;
            const int32_t u = ((-43 * rs - 85 * gs + 128 * bs + 128) >> 8) + 128;
            const int32_t v = ((128 * rs - 107 * gs - 21 * bs + 128) >> 8) + 128;
            uv[x] = uint8_t(u < 0 ? 0 : (u > 255 ? 255 : u));
            uv[x + 1U] = uint8_t(v < 0 ? 0 : (v > 255 ? 255 : v));
        }
    }
}

bool venc_encode(const NP_HAL::ImageView &img, uint8_t *out, size_t out_max, size_t &len, bool &keyframe)
{
    len = 0;
    keyframe = false;
    if (encoder == nullptr || img.width != config.width || img.height != config.height) {
        return false;
    }
    H264EncIn in;
    memset(&in, 0, sizeof(in));
    const uint32_t pixels = uint32_t(config.width) * config.height;
    if (img.format == NP_HAL::PixelFormat::RGB565 && img.stride == uint32_t(img.width) * 2U) {
        if (!set_input(H264ENC_RGB565)) {
            return false;
        }
        dcache_clean(img.data, img.size_bytes());
        in.busLuma = ptr_t(reinterpret_cast<uintptr_t>(img.data));
    } else if (img.format == NP_HAL::PixelFormat::RGB888) {
        if (!set_input(H264ENC_YUV420_SEMIPLANAR)) {
            return false;
        }
        rgb888_to_nv12(img, yuv_buf, yuv_buf + pixels);
        dcache_clean(yuv_buf, pixels * 3U / 2U);
        in.busLuma = ptr_t(reinterpret_cast<uintptr_t>(yuv_buf));
        in.busChromaU = ptr_t(reinterpret_cast<uintptr_t>(yuv_buf + pixels));
    } else {
        return false;
    }

    const uint16_t gop = config.gop ? config.gop : 30;
    keyframe = frame_count % gop == 0;
    in.codingType = keyframe ? H264ENC_INTRA_FRAME : H264ENC_PREDICTED_FRAME;
    in.timeIncrement = frame_count == 0 ? 0 : 1;
    in.ipf = H264ENC_REFERENCE_AND_REFRESH;
    in.ltrf = H264ENC_NO_REFERENCE_NO_REFRESH;
    in.pOutBuf = reinterpret_cast<u32 *>(stream_buf);
    in.busOutBuf = size_t(reinterpret_cast<uintptr_t>(stream_buf));
    in.outBufSize = sizeof(stream_buf);

    H264EncOut eo;
    memset(&eo, 0, sizeof(eo));
    const H264EncRet r = H264EncStrmEncode(encoder, &in, &eo, nullptr, nullptr, nullptr);
    if (r != H264ENC_FRAME_READY) {
        NP_HAL::get_HAL().console->printf("VENC: encode error %d\n", int(r));
        return false;
    }
    frame_count++;
    keyframe = eo.codingType == H264ENC_INTRA_FRAME;
    const size_t hdr = keyframe ? headers_len : 0;
    if (hdr + eo.streamSize > out_max) {
        return false;
    }
    memcpy(out, headers, hdr);
    memcpy(out + hdr, stream_buf, eo.streamSize);
    len = hdr + eo.streamSize;
    return true;
}

} // namespace HALN6

#endif
