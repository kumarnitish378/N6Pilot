// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_Display_LTDC.h"

#if NP_DISPLAY_LTDC_ENABLED

#include <NP_HAL_N6/lcd.h>
#include <string.h>

extern const NP_HAL::HAL& hal;

bool NP_Display_LTDC::init(const NP_HAL::ImageView &fb)
{
    if (fb.width != HALN6::lcd_width() || fb.height != HALN6::lcd_height() ||
        fb.format != NP_HAL::PixelFormat::RGB565) {
        hal.console->printf("Display: framebuffer is not the panel size\n");
        return false;
    }
    memset(fb.data, 0, fb.size_bytes());
    hal.util->cache_clean(fb.data, fb.size_bytes());
    return HALN6::lcd_init(fb.data);
}

void NP_Display_LTDC::present(const NP_HAL::ImageView &fb, uint32_t frame_id)
{
    (void)frame_id;
    HALN6::lcd_show(fb.data);
}

void NP_Display_LTDC::wait_ready()
{
    // at most one frame time (60 Hz panel)
    for (uint8_t i = 0; i < 25 && !HALN6::lcd_show_done(); i++) {
        hal.scheduler->delay(1);
    }
}

#endif
