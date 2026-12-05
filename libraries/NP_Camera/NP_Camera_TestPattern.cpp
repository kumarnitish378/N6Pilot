// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_Camera_TestPattern.h"

#if NP_CAMERA_TESTPATTERN_ENABLED

extern const NP_HAL::HAL& hal;

static uint8_t pattern[NP_Camera_TestPattern::WIDTH * NP_Camera_TestPattern::HEIGHT * 2] HAL_EXT_RAM_SECTION;

bool NP_Camera_TestPattern::init()
{
    return true;
}

bool NP_Camera_TestPattern::get_frame(NP_Camera::Frame &frame, uint32_t timeout_ms)
{
    // pace like a real sensor
    const uint32_t now = NP_HAL::millis();
    const uint32_t due = _last_ms + FRAME_INTERVAL_MS;
    if (int32_t(due - now) > 0) {
        if (due - now > timeout_ms) {
            hal.scheduler->delay(timeout_ms);
            return false;
        }
        hal.scheduler->delay(due - now);
    }
    _last_ms = NP_HAL::millis();
    _frame_id++;

    NP_HAL::ImageView img = NP_HAL::ImageView::make(pattern, WIDTH, HEIGHT, NP_HAL::PixelFormat::RGB565);

    // background: dark vertical gradient
    for (uint16_t y = 0; y < HEIGHT; y++) {
        hal.gfx->fill_rect(img, 0, y, WIDTH, 1, uint32_t(y * 48 / HEIGHT) * 0x010101U);
    }
    // square bouncing along a Lissajous path
    const int32_t sq = 48;
    const uint32_t t = _frame_id;
    const int32_t px = int32_t((t * 3) % (2 * (WIDTH - sq)));
    const int32_t py = int32_t((t * 2) % (2 * (HEIGHT - sq)));
    const int32_t x = px < WIDTH - sq ? px : 2 * (WIDTH - sq) - px;
    const int32_t y = py < HEIGHT - sq ? py : 2 * (HEIGHT - sq) - py;
    hal.gfx->fill_rect(img, x, y, sq, sq, 0xFFFFFF);
    hal.gfx->wait();

    frame.image = img;
    frame.frame_id = _frame_id;
    return true;
}

#endif
