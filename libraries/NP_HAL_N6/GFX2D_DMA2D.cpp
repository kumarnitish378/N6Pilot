// SPDX-License-Identifier: GPL-3.0-or-later
/*
  DMA2D (Chrom-ART) for NP_HAL::GFX2D. UNTESTED on hardware.

  The DMA2D copies with pixel format conversion and fills rectangles; it does
  not scale. A blit whose source and destination sizes match runs on the
  DMA2D, a scaled blit runs on the CPU (the camera pipeline normally delivers
  display-sized frames from the DCMIPP, so the CPU path is the exception).

  One operation is in flight at a time; it runs while the caller does other
  work, and every next operation (or wait()) first waits for it. Caches: the
  source is cleaned before the DMA2D reads it, the destination is cleaned and
  invalidated before and invalidated again after.
 */
#include "GFX2D_DMA2D.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "n6_regs.h"

using namespace NP_HAL;

namespace HALN6 {

static constexpr uint32_t RIF_MASTER_DMA2D = 8;
static constexpr uint32_t MODE_M2M = 0, MODE_M2M_PFC = 1, MODE_R2M = 3;
static constexpr uint32_t CM_RGB888 = 1, CM_RGB565 = 2;
static constexpr uint32_t MIN_HW_PIXELS = 256;     // smaller fills are faster on the CPU

static bool dma2d_format(PixelFormat f, uint32_t &cm)
{
    switch (f) {
    case PixelFormat::RGB888: cm = CM_RGB888; return true;
    case PixelFormat::RGB565: cm = CM_RGB565; return true;
    default:                  return false;
    }
}

bool GFX2D_DMA2D::init()
{
    RCC->AHB5ENSR = RCC_AHB5ENSR_DMA2DENS_Msk;
    (void)RCC->AHB5ENR;
    rif_master_secure(RIF_MASTER_DMA2D);
    rif_slave_secure(3, 5);
    DMA2D->CR = 0;
    DMA2D->IFCR = 0x3FU;
    // AXI master: no dead time between bursts
    DMA2D->AMTCR = 0;
    irq_attach(DMA2D_IRQn, irq, this, 6);
    _ready = true;
    return true;
}

void GFX2D_DMA2D::irq(void *arg)
{
    GFX2D_DMA2D *self = static_cast<GFX2D_DMA2D *>(arg);
    const uint32_t isr = DMA2D->ISR;
    DMA2D->IFCR = isr & 0x3FU;
    if ((isr & (DMA2D_ISR_TEIF_Msk | DMA2D_ISR_CEIF_Msk)) != 0) {
        self->_errors++;
    }
    self->_done.signal_ISR();
}

void GFX2D_DMA2D::start(uint32_t cr, uint8_t *dst, uint32_t dst_len)
{
    _dst = dst;
    _dst_len = dst_len;
    _busy = true;
    DMA2D->IFCR = 0x3FU;
    DMA2D->CR = cr | DMA2D_CR_TCIE_Msk | DMA2D_CR_TEIE_Msk | DMA2D_CR_CEIE_Msk | DMA2D_CR_START_Msk;
}

void GFX2D_DMA2D::wait()
{
    if (!_busy) {
        return;
    }
    // 800x480 RGB565 is ~1.5 MB of traffic; 100 ms is far more than that takes
    if (!_done.wait(100)) {
        DMA2D->CR = DMA2D_CR_ABORT_Msk;
        wait_bits(DMA2D->CR, DMA2D_CR_START_Msk, 0, 100000U);
        _errors++;
    }
    dcache_invalidate(_dst, _dst_len);
    _busy = false;
}

static void dst_prepare(const ImageView &dst, uint8_t *first, uint32_t len)
{
    (void)dst;
    // dirty lines in the area would be written back over the DMA2D's pixels
    const uintptr_t a = uintptr_t(first) & ~uintptr_t(31);
    SCB_CleanInvalidateDCache_by_Addr(reinterpret_cast<void *>(a), int32_t(uintptr_t(first) + len - a));
}

bool GFX2D_DMA2D::blit_scaled(const ImageView &src, ImageView &dst)
{
    wait();
    uint32_t src_cm, dst_cm;
    if (!_ready || src.width != dst.width || src.height != dst.height ||
        !dma2d_format(src.format, src_cm) || !dma2d_format(dst.format, dst_cm)) {
        return GFX2D_Software::blit_scaled(src, dst);
    }
    const uint32_t sbpp = bytes_per_pixel(src.format), dbpp = bytes_per_pixel(dst.format);
    if ((src.stride % sbpp) != 0 || (dst.stride % dbpp) != 0) {
        return GFX2D_Software::blit_scaled(src, dst);
    }
    dcache_clean(src.data, src.size_bytes());
    dst_prepare(dst, dst.data, dst.size_bytes());

    DMA2D->FGMAR = uint32_t(uintptr_t(src.data));
    DMA2D->FGOR = src.stride / sbpp - src.width;
    // our RGB888 is R,G,B in memory; the DMA2D's is B,G,R: swap red and blue
    DMA2D->FGPFCCR = (src_cm << DMA2D_FGPFCCR_CM_Pos) |
                     (src.format == PixelFormat::RGB888 ? DMA2D_FGPFCCR_RBS_Msk : 0U);
    DMA2D->OMAR = uint32_t(uintptr_t(dst.data));
    DMA2D->OOR = dst.stride / dbpp - dst.width;
    DMA2D->OPFCCR = (dst_cm << DMA2D_OPFCCR_CM_Pos) |
                    (dst.format == PixelFormat::RGB888 ? DMA2D_OPFCCR_RBS_Msk : 0U);
    DMA2D->NLR = (uint32_t(dst.width) << DMA2D_NLR_PL_Pos) | dst.height;
    const uint32_t mode = src.format == dst.format ? MODE_M2M : MODE_M2M_PFC;
    start(mode << DMA2D_CR_MODE_Pos, dst.data, dst.size_bytes());
    return true;
}

void GFX2D_DMA2D::fill_rect(ImageView &dst, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb)
{
    wait();
    // clip
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > int32_t(dst.width)) { w = int32_t(dst.width) - x; }
    if (y + h > int32_t(dst.height)) { h = int32_t(dst.height) - y; }
    if (w <= 0 || h <= 0) {
        return;
    }
    uint32_t cm;
    if (!_ready || !dma2d_format(dst.format, cm) || uint32_t(w * h) < MIN_HW_PIXELS) {
        GFX2D_Software::fill_rect(dst, x, y, w, h, rgb);
        return;
    }
    const uint32_t bpp = bytes_per_pixel(dst.format);
    const uint8_t r = uint8_t(rgb >> 16), g = uint8_t(rgb >> 8), b = uint8_t(rgb);
    uint32_t colour;
    if (dst.format == PixelFormat::RGB565) {
        colour = (uint32_t(r >> 3) << 11) | (uint32_t(g >> 2) << 5) | (b >> 3);
    } else {
        colour = (uint32_t(b) << 16) | (uint32_t(g) << 8) | r;     // bytes R,G,B in memory
    }
    uint8_t *first = dst.data + uint32_t(y) * dst.stride + uint32_t(x) * bpp;
    const uint32_t len = uint32_t(h - 1) * dst.stride + uint32_t(w) * bpp;
    dst_prepare(dst, first, len);

    DMA2D->OPFCCR = cm << DMA2D_OPFCCR_CM_Pos;
    DMA2D->OCOLR = colour;
    DMA2D->OMAR = uint32_t(uintptr_t(first));
    DMA2D->OOR = dst.stride / bpp - uint32_t(w);
    DMA2D->NLR = (uint32_t(w) << DMA2D_NLR_PL_Pos) | uint32_t(h);
    start(MODE_R2M << DMA2D_CR_MODE_Pos, first, len);
}

} // namespace HALN6

#endif
