// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_Camera_DCMIPP.h"

#if NP_CAMERA_DCMIPP_ENABLED

#include <NP_HAL_N6/camera.h>

extern const NP_HAL::HAL& hal;

static constexpr uint32_t DISPLAY_BYTES = uint32_t(NP_CAMERA_DCMIPP_WIDTH) * NP_CAMERA_DCMIPP_HEIGHT * 2U;
static uint8_t display_buf[3][DISPLAY_BYTES] HAL_EXT_RAM_SECTION NP_ALIGNED(HAL_CACHE_LINE_SIZE);

bool NP_Camera_DCMIPP::init()
{
    if (_nn_input.format != NP_HAL::PixelFormat::RGB888 ||
        _nn_input.stride != uint32_t(_nn_input.width) * 3U) {
        hal.console->printf("Camera: the DCMIPP writes packed RGB888 NN input only\n");
        return false;
    }
    HALN6::CameraConfig cfg {};
    for (uint8_t i = 0; i < 3; i++) {
        cfg.display[i] = display_buf[i];
    }
    cfg.disp_w = NP_CAMERA_DCMIPP_WIDTH;
    cfg.disp_h = NP_CAMERA_DCMIPP_HEIGHT;
    cfg.nn = _nn_input.data;
    cfg.nn_w = _nn_input.width;
    cfg.nn_h = _nn_input.height;
    if (!HALN6::camera_init(cfg)) {
        hal.console->printf("Camera: %s\n", HALN6::camera_error());
        return false;
    }
    return true;
}

bool NP_Camera_DCMIPP::get_frame(NP_Camera::Frame &frame, uint32_t timeout_ms)
{
    uint8_t *disp;
    uint32_t id;
    if (!HALN6::camera_get_frame(timeout_ms, disp, id)) {
        return false;
    }
    frame.image = NP_HAL::ImageView::make(disp, NP_CAMERA_DCMIPP_WIDTH, NP_CAMERA_DCMIPP_HEIGHT,
                                          NP_HAL::PixelFormat::RGB565);
    frame.frame_id = id;
    if ((++_frames % NP_CAMERA_DCMIPP_AE_EVERY) == 0) {
        HALN6::camera_auto_exposure(mean_luma());
    }
    return true;
}

void NP_Camera_DCMIPP::release()
{
    HALN6::camera_release();
}

uint32_t NP_Camera_DCMIPP::dropped() const
{
    return HALN6::camera_dropped();
}

// mean of (R + 2G + B) / 4 over every 4th pixel of every 4th row of the NN image
uint8_t NP_Camera_DCMIPP::mean_luma() const
{
    uint32_t sum = 0, n = 0;
    for (uint32_t y = 0; y < _nn_input.height; y += 4) {
        const uint8_t *row = _nn_input.data + y * _nn_input.stride;
        for (uint32_t x = 0; x < _nn_input.width; x += 4) {
            const uint8_t *p = row + x * 3U;
            sum += (uint32_t(p[0]) + 2U * p[1] + p[2]) / 4U;
            n++;
        }
    }
    return n ? uint8_t(sum / n) : 0;
}

#endif
