// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_Display_LTDC.h"

#if NP_DISPLAY_LTDC_ENABLED

extern const NP_HAL::HAL& hal;

bool NP_Display_LTDC::init()
{
    // TODO: LTDC clock + timings for the DK panel, layer 1 RGB565, backlight
    hal.console->printf("Display: LTDC backend not implemented yet\n");
    return false;
}

void NP_Display_LTDC::present(const NP_HAL::ImageView &fb, uint32_t frame_id)
{
    (void)fb;
    (void)frame_id;
}

#endif
