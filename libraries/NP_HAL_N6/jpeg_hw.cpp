// SPDX-License-Identifier: GPL-3.0-or-later
/*
  STM32N6 JPEG encoder with GPDMA1 in and out. See jpeg_hw.h. UNTESTED on
  hardware.

  A GPDMA block is at most 65535 bytes, so both directions run in chunks:
  each transfer-complete interrupt programs the next chunk. At end of
  conversion the output DMA is suspended, its count read, and the words
  still in the output FIFO (fewer than one burst) are read by the CPU.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "jpeg_hw.h"
#include "n6_regs.h"

#include <string.h>

using NP_HAL::ImageView;
using NP_HAL::PixelFormat;

namespace HALN6 {

static constexpr uint32_t REQ_JPEG_RX = 0, REQ_JPEG_TX = 1;     // GPDMA1 requests
static constexpr uint32_t CHUNK = 65504;                        // 2047 bursts of 32 bytes
static constexpr uint32_t BURST_WORDS = 8;
static constexpr uint32_t MEM_PORT = 1;                         // GPDMA port 1: memory

static uint8_t mcu_buf[HAL_N6_JPEG_MAX_PIXELS * 3U / 2U] HAL_EXT_RAM_SECTION __attribute__((aligned(32)));

static DMA_Channel_TypeDef *dma_in, *dma_out;
static bool ready;
static NP_HAL::BinarySemaphore done;

// transfer state, shared with the interrupts
static volatile const uint8_t *in_next;
static volatile uint32_t in_left;
static uint8_t *out_base;
static volatile uint32_t out_chunk_start;    // offset of the chunk being written
static volatile uint32_t out_chunk_len;
static uint32_t out_cap;
static volatile bool out_overflow, dma_error;

static void dma_start(DMA_Channel_TypeDef *c, uint32_t src, uint32_t dst, uint32_t len)
{
    c->CFCR = 0x7F00U;
    c->CBR1 = len;
    c->CSAR = src;
    c->CDAR = dst;
    c->CCR = DMA_CCR_TCIE_Msk | DMA_CCR_DTEIE_Msk | DMA_CCR_ULEIE_Msk | DMA_CCR_USEIE_Msk |
             (MEM_PORT << DMA_CCR_LAP_Pos) | DMA_CCR_EN_Msk;
}

static void in_next_chunk()
{
    const uint32_t n = MIN_U32(in_left, CHUNK);
    if (n == 0) {
        return;
    }
    const uint32_t src = uint32_t(uintptr_t(in_next));
    in_next += n;
    in_left -= n;
    dma_start(dma_in, src, uint32_t(uintptr_t(&JPEG->DIR)), n);
}

static void out_next_chunk()
{
    const uint32_t start = out_chunk_start + out_chunk_len;
    // whole bursts only; the codec stops when the output does not fit
    const uint32_t n = MIN_U32((out_cap - start) & ~31U, CHUNK);
    out_chunk_start = start;
    out_chunk_len = n;
    if (n == 0) {
        out_overflow = true;
        return;
    }
    dma_start(dma_out, uint32_t(uintptr_t(&JPEG->DOR)), uint32_t(uintptr_t(out_base + start)), n);
}

static void dma_in_irq(void *)
{
    const uint32_t csr = dma_in->CSR;
    dma_in->CFCR = csr & 0x7F00U;
    if ((csr & (DMA_CSR_DTEF_Msk | DMA_CSR_ULEF_Msk | DMA_CSR_USEF_Msk)) != 0) {
        dma_error = true;
        done.signal_ISR();
        return;
    }
    if ((csr & DMA_CSR_TCF_Msk) != 0) {
        in_next_chunk();
    }
}

static void dma_out_irq(void *)
{
    const uint32_t csr = dma_out->CSR;
    dma_out->CFCR = csr & 0x7F00U;
    if ((csr & (DMA_CSR_DTEF_Msk | DMA_CSR_ULEF_Msk | DMA_CSR_USEF_Msk)) != 0) {
        dma_error = true;
        done.signal_ISR();
        return;
    }
    if ((csr & DMA_CSR_TCF_Msk) != 0) {
        out_next_chunk();
        if (out_overflow) {
            done.signal_ISR();
        }
    }
}

static void jpeg_irq(void *)
{
    if ((JPEG->SR & JPEG_SR_EOCF) != 0) {
        JPEG->CR &= ~JPEG_CR_EOCIE;
        done.signal_ISR();
    }
}

bool jpeg_hw_init(const JpegHuffMem &huff)
{
    IRQn_Type irq_in, irq_out;
    dma_in = dma_alloc(irq_in);
    dma_out = dma_alloc(irq_out);
    if (dma_in == nullptr || dma_out == nullptr) {
        return false;
    }
    RCC->AHB5ENSR = RCC_AHB5ENSR_JPEGENS_Msk;
    (void)RCC->AHB5ENR;
    rif_slave_secure(3, 0);

    JPEG->CR = JPEG_CR_JCEN;
    JPEG->CONFR0 = 0;
    JPEG->CR |= JPEG_CR_IFF | JPEG_CR_OFF;
    JPEG->CFR = JPEG_CFR_CEOCF | JPEG_CFR_CHPDF;
    for (uint8_t t = 0; t < 2; t++) {
        volatile uint32_t *ac = t == 0 ? JPEG->HUFFENC_AC0 : JPEG->HUFFENC_AC1;
        volatile uint32_t *dc = t == 0 ? JPEG->HUFFENC_DC0 : JPEG->HUFFENC_DC1;
        for (uint8_t i = 0; i < 88; i++) {
            ac[i] = huff.ac[t][i];
        }
        for (uint8_t i = 0; i < 8; i++) {
            dc[i] = huff.dc[t][i];
        }
    }

    // input: memory -> JPEG_DIR, words, bursts of 8, request from the destination
    dma_in->CTR1 = DMA_CTR1_SINC | (2U << DMA_CTR1_SDW_LOG2_Pos) | (2U << DMA_CTR1_DDW_LOG2_Pos) |
                   ((BURST_WORDS - 1U) << DMA_CTR1_SBL_1_Pos) | ((BURST_WORDS - 1U) << DMA_CTR1_DBL_1_Pos) |
                   (MEM_PORT << DMA_CTR1_SAP_Pos) | DMA_CTR1_SSEC | DMA_CTR1_DSEC;
    dma_in->CTR2 = REQ_JPEG_RX | DMA_CTR2_DREQ;
    dma_in->CLLR = 0;
    // output: JPEG_DOR -> memory
    dma_out->CTR1 = DMA_CTR1_DINC | (2U << DMA_CTR1_SDW_LOG2_Pos) | (2U << DMA_CTR1_DDW_LOG2_Pos) |
                    ((BURST_WORDS - 1U) << DMA_CTR1_SBL_1_Pos) | ((BURST_WORDS - 1U) << DMA_CTR1_DBL_1_Pos) |
                    (MEM_PORT << DMA_CTR1_DAP_Pos) | DMA_CTR1_SSEC | DMA_CTR1_DSEC;
    dma_out->CTR2 = REQ_JPEG_TX;
    dma_out->CLLR = 0;

    irq_attach(irq_in, dma_in_irq, nullptr, 6);
    irq_attach(irq_out, dma_out_irq, nullptr, 6);
    irq_attach(JPEG_IRQn, jpeg_irq, nullptr, 6);
    ready = true;
    return true;
}

// ------------------------------------------------------ image -> MCUs (4:2:0) ----

static inline void rgb_at(const ImageView &img, uint32_t x, uint32_t y, int32_t &r, int32_t &g, int32_t &b)
{
    x = MIN_U32(x, img.width - 1U);
    y = MIN_U32(y, img.height - 1U);
    const uint8_t *row = img.data + y * img.stride;
    if (img.format == PixelFormat::RGB888) {
        const uint8_t *p = row + x * 3U;
        r = p[0]; g = p[1]; b = p[2];
    } else if (img.format == PixelFormat::RGB565) {
        const uint32_t v = uint32_t(row[x * 2U]) | (uint32_t(row[x * 2U + 1U]) << 8);
        r = int32_t(((v >> 11) & 0x1FU) << 3 | ((v >> 13) & 7U));
        g = int32_t(((v >> 5) & 0x3FU) << 2 | ((v >> 9) & 3U));
        b = int32_t((v & 0x1FU) << 3 | ((v >> 2) & 7U));
    } else {
        r = g = b = row[x];
    }
}

static inline uint8_t clamp8(int32_t v)
{
    return uint8_t(v < 0 ? 0 : (v > 255 ? 255 : v));
}

static uint32_t to_mcus(const ImageView &img)
{
    uint8_t *o = mcu_buf;
    for (uint32_t my = 0; my < img.height; my += 16) {
        for (uint32_t mx = 0; mx < img.width; mx += 16) {
            int32_t cb[64] = {}, cr[64] = {};
            for (uint32_t py = 0; py < 16; py++) {
                for (uint32_t px = 0; px < 16; px++) {
                    int32_t r, g, b;
                    rgb_at(img, mx + px, my + py, r, g, b);
                    // BT.601 full range, 16-bit fixed point
                    const uint32_t blk = ((py >> 3) << 1) | (px >> 3);
                    o[blk * 64U + ((py & 7U) << 3) + (px & 7U)] =
                        clamp8((19595 * r + 38470 * g + 7471 * b + 32768) >> 16);
                    const uint32_t ci = ((py >> 1) << 3) | (px >> 1);
                    cb[ci] += (-11056 * r - 21712 * g + 32768 * b) >> 2;
                    cr[ci] += (32768 * r - 27440 * g - 5328 * b) >> 2;
                }
            }
            for (uint8_t i = 0; i < 64; i++) {
                o[256 + i] = clamp8(((cb[i] + 32768) >> 16) + 128);
                o[320 + i] = clamp8(((cr[i] + 32768) >> 16) + 128);
            }
            o += 384;
        }
    }
    return uint32_t(o - mcu_buf);
}

// ---------------------------------------------------------------- encode ----

bool jpeg_hw_encode(const ImageView &img, const uint8_t lq[64], const uint8_t cq[64],
                    uint8_t *out, size_t out_max, size_t &scan_len)
{
    static const uint8_t zz[64] = {
         0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
        12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
        35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
        58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
    };
    const uint32_t mcu_w = (img.width + 15U) / 16U, mcu_h = (img.height + 15U) / 16U;
    if (!ready || !img.valid() || mcu_w * mcu_h * 384U > sizeof(mcu_buf) ||
        (uintptr_t(out) & 3U) != 0 || out_max < 64U) {
        return false;
    }
    const uint32_t in_len = to_mcus(img);
    dcache_clean(mcu_buf, in_len);
    SCB_CleanInvalidateDCache_by_Addr(out, int32_t(out_max));

    JPEG->CONFR0 = 0;
    JPEG->CR = JPEG_CR_JCEN;
    JPEG->CR |= JPEG_CR_IFF | JPEG_CR_OFF;
    JPEG->CFR = JPEG_CFR_CEOCF | JPEG_CFR_CHPDF;
    for (uint8_t w = 0; w < 16; w++) {
        uint32_t l = 0, c = 0;
        for (uint8_t j = 0; j < 4; j++) {
            l |= uint32_t(lq[zz[w * 4 + j]]) << (8U * j);
            c |= uint32_t(cq[zz[w * 4 + j]]) << (8U * j);
        }
        JPEG->QMEM0[w] = l;
        JPEG->QMEM1[w] = c;
    }
    // encode, YCbCr, 3 components in frame and scan, no header
    JPEG->CONFR1 = JPEG_CONFR1_NF_1 | JPEG_CONFR1_NS_1 | JPEG_CONFR1_COLORSPACE_0 |
                   (uint32_t(img.height) << JPEG_CONFR1_YSIZE_Pos);
    JPEG->CONFR2 = mcu_w * mcu_h - 1U;
    JPEG->CONFR3 = uint32_t(img.width) << JPEG_CONFR3_XSIZE_Pos;
    JPEG->CONFR4 = JPEG_CONFR4_HSF_1 | JPEG_CONFR4_VSF_1 | (3U << JPEG_CONFR4_NB_Pos);      // Y 2x2, 4 blocks
    JPEG->CONFR5 = JPEG_CONFR5_HSF_0 | JPEG_CONFR5_VSF_0 | JPEG_CONFR5_QT_0 | JPEG_CONFR5_HA | JPEG_CONFR5_HD;
    JPEG->CONFR6 = JPEG_CONFR6_HSF_0 | JPEG_CONFR6_VSF_0 | JPEG_CONFR6_QT_0 | JPEG_CONFR6_HA | JPEG_CONFR6_HD;
    JPEG->CONFR7 = 0;

    in_next = mcu_buf;
    in_left = in_len;
    out_base = out;
    out_cap = uint32_t(out_max);
    out_chunk_start = 0;
    out_chunk_len = 0;
    out_overflow = false;
    dma_error = false;
    done.wait(0);
    in_next_chunk();
    out_next_chunk();
    JPEG->CR |= JPEG_CR_IDMAEN | JPEG_CR_ODMAEN | JPEG_CR_EOCIE;
    JPEG->CONFR0 = JPEG_CONFR0_START;

    const bool finished = done.wait(200);
    JPEG->CR &= ~(JPEG_CR_IDMAEN | JPEG_CR_ODMAEN | JPEG_CR_EOCIE);

    // stop the output DMA where it is
    dma_out->CCR |= DMA_CCR_SUSP_Msk;
    wait_bits(dma_out->CSR, DMA_CSR_SUSPF_Msk, DMA_CSR_SUSPF_Msk, 100000U);
    const uint32_t left = (dma_out->CBR1 & DMA_CBR1_BNDT_Msk) >> DMA_CBR1_BNDT_Pos;
    uint32_t n = out_chunk_start + (out_chunk_len - left);
    dma_out->CCR = DMA_CCR_RESET_Msk;
    dma_in->CCR = DMA_CCR_RESET_Msk;
    dcache_invalidate(out, n);

    if (!finished || dma_error || out_overflow || (JPEG->SR & JPEG_SR_EOCF) == 0) {
        JPEG->CONFR0 = 0;
        return false;
    }
    // the last words (less than a burst) are still in the output FIFO
    while ((JPEG->SR & JPEG_SR_OFNEF) != 0 && n + 4U <= out_max) {
        const uint32_t w = JPEG->DOR;
        memcpy(out + n, &w, 4);
        n += 4;
    }
    JPEG->CFR = JPEG_CFR_CEOCF;
    JPEG->CONFR0 = 0;
    // the last word may be padded; if the codec wrote an EOI, the caller adds its own
    while (n >= 2 && out[n - 2] == 0xFF && out[n - 1] == 0xD9) {
        n -= 2;
    }
    scan_len = n;
    return true;
}

} // namespace HALN6

#endif
