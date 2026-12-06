// SPDX-License-Identifier: GPL-3.0-or-later
/*
  LTDC layer 1 showing an RGB565 framebuffer on the board's RGB panel.
  Used by NP_Display_LTDC. UNTESTED on hardware.
 */
#pragma once

#include <stdint.h>

namespace HALN6 {

// panel on, layer 1 scanning fb (width x height RGB565, from board_config.h)
bool lcd_init(const void *fb);
uint16_t lcd_width();
uint16_t lcd_height();
// show fb from the next vertical blank on
void lcd_show(const void *fb);
// true once the last lcd_show() took effect (the previous buffer is free)
bool lcd_show_done();

} // namespace HALN6
