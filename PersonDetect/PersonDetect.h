// SPDX-License-Identifier: GPL-3.0-or-later
/*
  PersonDetect: camera -> NPU -> detections -> display / MAVLink / DroneCAN.

  Per frame:
    1. camera delivers a frame and writes the NN input into NPU RAM
       (DCMIPP pipe 2 on the board, DMA2D/software scale otherwise)
    2. NPU inference starts (asynchronous)
    3. while the NPU runs, the frame is blitted to the display framebuffer
    4. wait for the NPU, decode + NMS, draw boxes, present
    5. results go back to the frame sender; a summary goes to the telemetry
       thread, which runs MAVLink and DroneCAN on its own (heartbeats keep
       going while the main thread waits for the camera or the NPU)

  SITL options (./build/sitl/bin/persondetect --help):
    --camera=udp|testpattern   --npu=sitl|stub   --display=udp|none
    --model=<name>             --camera-port=N   --npu-server=ip:port
    --display-to=ip:port       --mavlink-to=ip:port|none   --sysid=N
    --max-frames=N
 */
#pragma once

#include <NP_HAL/NP_HAL.h>
#include <NP_Camera/NP_Camera.h>
#include <NP_Display/NP_Display.h>
#include <NP_DroneCAN/NP_DroneCAN.h>
#include <NP_NPU/NP_NPU.h>
#include <NP_ObjectDetect/NP_ObjectDetect.h>
#include <GCS_MAVLink/GCS.h>
#include <NP_SerialManager/NP_SerialManager.h>

#include "config.h"

class PersonDetect : public NP_HAL::HAL::Callbacks {
public:
    void setup() override;
    void loop() override;

private:
    void report(const NP_ObjectDetect::Results &res);
    static void telemetry_thread(void *arg);
    void telemetry_update();
    void update_stats();
    void print_help() const;

    NP_Camera camera;
    NP_NPU npu;
    NP_Display display;
    NP_ObjectDetect detector;
    NP_SerialManager serial_manager;
#if HAL_GCS_ENABLED
    GCS gcs;
#endif
#if HAL_ENABLE_DRONECAN_DRIVERS
    NP_DroneCAN dronecan;
#endif

    // latest detection summary, main thread -> telemetry thread
    struct Telemetry {
        bool fresh;
        uint16_t count;
        float x0, y0, x1, y1;       // best detection, 0..1 of the image
    };
    NP_HAL::Semaphore telem_sem;
    Telemetry telem;

    NP_ObjectDetect::Results results;
    uint8_t results_pkt[NP_ObjectDetect::Results::MAX_ENCODED_SIZE];

    bool ready;
    uint32_t max_frames;
    uint32_t frames;

    // timing, microseconds summed over the stats window
    struct {
        uint32_t window_start_ms;
        uint64_t capture_us;
        uint64_t npu_us;
        uint64_t post_us;
        uint64_t display_us;
    } stats;
};
