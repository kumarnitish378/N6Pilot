// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <NP_HAL/NP_HAL.h>

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

namespace HALN6 {

// DMA2D copy / pixel format conversion / fill; scaled blits fall back to the CPU
class GFX2D_DMA2D : public NP_HAL::GFX2D_Software {
public:
    bool init();
    bool blit_scaled(const NP_HAL::ImageView &src, NP_HAL::ImageView &dst) override;
    void fill_rect(NP_HAL::ImageView &dst, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb) override;
    void wait() override;
    uint32_t errors() const { return _errors; }

private:
    static void irq(void *arg);
    void start(uint32_t cr, uint8_t *dst, uint32_t dst_len);

    bool _ready;
    volatile bool _busy;
    uint8_t *_dst;
    uint32_t _dst_len;
    uint32_t _errors;
    NP_HAL::BinarySemaphore _done;
};

} // namespace HALN6

#endif
