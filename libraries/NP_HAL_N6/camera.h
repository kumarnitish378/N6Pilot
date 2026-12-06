// SPDX-License-Identifier: GPL-3.0-or-later
/*
  MIPI CSI-2 camera (IMX335 module on the STM32N6570-DK) through the CSI-2
  host and the DCMIPP. Used by NP_Camera_DCMIPP. UNTESTED on hardware.

    sensor 2592x1944 RAW10, 2 lanes, 30 fps
      -> CSI-2 host, virtual channel 0
      -> DCMIPP pipe 1: black level, demosaic, downsize -> display RGB565,
         continuous, three buffers (DCMIPP writes one, one is ready, the
         application holds one)
      -> DCMIPP pipe 2 (same ISP output): decimate, downsize -> NN input
         RGB888, one snapshot per camera_get_frame(), written straight into
         the NPU input buffer
 */
#pragma once

#include <stdint.h>

namespace HALN6 {

struct CameraConfig {
    uint8_t *display[3];        // 16-byte aligned, disp_w * disp_h * 2 each
    uint16_t disp_w, disp_h;
    uint8_t *nn;                // 16-byte aligned, nn_w * nn_h * 3
    uint16_t nn_w, nn_h;
};

bool camera_init(const CameraConfig &cfg);
const char *camera_error();
// next frame: the NN input is written; display = newest display buffer,
// held until camera_release()
bool camera_get_frame(uint32_t timeout_ms, uint8_t *&display, uint32_t &frame_id);
void camera_release();
uint32_t camera_dropped();
// simple auto exposure: mean luma of the NN image (0..255) -> sensor gain
void camera_auto_exposure(uint8_t mean_luma);

} // namespace HALN6
