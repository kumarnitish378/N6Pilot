// SPDX-License-Identifier: GPL-3.0-or-later
/*
  STM32N6570-DK LCD (800x480 RGB) through the LTDC. UNTESTED on hardware.

  LTDC layer 1 scans an RGB565 framebuffer in PSRAM. Double buffered: the
  frontend draws into one buffer while the LTDC shows the other; present()
  swaps them at the next vertical blank, so drawing never tears.
 */
#pragma once

#include "NP_Display_Backend.h"

#if NP_DISPLAY_LTDC_ENABLED

class NP_Display_LTDC : public NP_Display_Backend {
public:
    bool init(const NP_HAL::ImageView &fb) override;
    const char *name() const override { return "ltdc"; }
    void present(const NP_HAL::ImageView &fb, uint32_t frame_id) override;
    bool double_buffered() const override { return true; }
    void wait_ready() override;
};

#endif
