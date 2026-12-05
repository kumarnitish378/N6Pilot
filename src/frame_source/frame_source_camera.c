/*
 * frame_source_camera.c - MIPI CSI-2 camera source (STM32N6570-DK, board only).
 *
 * TODO(board): implement with the STM32CubeN6 camera middleware / BSP:
 *   - IMX335 sensor driver + ISP (exposure, white balance)
 *   - DCMIPP pipe for the NN input (NN_IN_W x NN_IN_H, RGB888)
 *   - DCMIPP pipe for the display (DISPLAY_W x DISPLAY_H, RGB565)
 * Fill frame_t exactly like frame_source_udp.c does, so nothing downstream changes.
 */
#include "frame_source.h"

#if FRAME_SOURCE == FRAME_SRC_CAMERA
#error "TODO(board): camera frame source not implemented yet - use FRAME_SOURCE=FRAME_SRC_UDP"
#endif
