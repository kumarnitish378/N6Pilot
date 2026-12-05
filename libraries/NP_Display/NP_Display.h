// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_Display: RGB565 framebuffer, drawn with hal.gfx (DMA2D on the STM32N6)
  and shown on the board LCD (LTDC) or streamed to Tools/vision/display_viewer.py.

      display.draw_image(frame.image);      // scaled blit, may run async
      display.draw_box(x, y, w, h, 0x00FF00);
      display.present(frame_id);
 */
#pragma once

#include <NP_Common/NP_Common.h>
#include <NP_HAL/NP_HAL.h>
#include "NP_Display_config.h"

class NP_Display_Backend;

class NP_Display {
public:
    NP_Display();
    CLASS_NO_COPY(NP_Display);

    static NP_Display *get_singleton() { return _singleton; }

    enum class Type : uint8_t {
        NONE = 0,
        UDP  = 1,
        LTDC = 2,
    };

    static constexpr uint16_t WIDTH = NP_DISPLAY_WIDTH;
    static constexpr uint16_t HEIGHT = NP_DISPLAY_HEIGHT;

    bool init(Type type);
    static Type type_from_name(const char *name);
    static Type default_type();
    bool enabled() const { return _backend != nullptr; }

    // whole image, scaled to the screen
    void draw_image(const NP_HAL::ImageView &img);
    // rectangle outline in screen pixels, colour 0xRRGGBB
    void draw_box(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb, uint8_t thickness = 3);
    // finish drawing and show the frame
    void present(uint32_t frame_id);

    const char *name() const;

private:
    static NP_Display *_singleton;

    NP_Display_Backend *_backend = nullptr;
    NP_HAL::ImageView _fb {};
};
