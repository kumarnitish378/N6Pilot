// SPDX-License-Identifier: GPL-3.0-or-later
/*
  STM32N6570-DK LCD (800x480 RGB) through LTDC. NOT IMPLEMENTED YET.

  Plan: LTDC layer 1 RGB565 scanning a PSRAM framebuffer; double buffered,
  present() swaps the layer address at the next vertical blank (shadow
  reload) so drawing never tears. The camera/NPU pipeline is unaffected.
 */
#pragma once

#include "NP_Display_Backend.h"

#if NP_DISPLAY_LTDC_ENABLED

class NP_Display_LTDC : public NP_Display_Backend {
public:
    bool init() override;
    const char *name() const override { return "ltdc"; }
    void present(const NP_HAL::ImageView &fb, uint32_t frame_id) override;
};

#endif
