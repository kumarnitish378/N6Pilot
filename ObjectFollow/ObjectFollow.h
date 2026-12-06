// SPDX-License-Identifier: GPL-3.0-or-later
/*
  ObjectFollow: detect, track and follow one object with a multicopter.

  Vision loop (main thread), per frame:
    camera -> NPU -> detections -> NP_Tracker (Kalman + IoU, stable ids)
    -> pick / keep the locked target -> display (target in red, others green)

  Guidance loop (telemetry thread, every OBJECTFOLLOW_CONTROL_PERIOD_MS):
    NP_FollowController turns the target into a body-frame velocity and yaw
    rate. SET_POSITION_TARGET_LOCAL_NED goes to the autopilot only while
    its heartbeat is fresh, it is armed and it is in a mode that accepts
    guidance (MAV_MODE_FLAG_GUIDED_ENABLED). When the target is lost the
    command ramps to zero (hover); arming and the mode stay with the pilot.
    CAMERA_TRACKING_IMAGE_STATUS and NAMED_VALUE_FLOAT (FOL_ID, FOL_VX,
    FOL_YAWR) go out all the time, so a GCS can watch it on the ground.

  SITL: ./build/sitl/bin/objectfollow --camera=testpattern --npu=stub
        (the stub NPU reports the brightest area: the moving square)
  Options: as PersonDetect, plus --class=N  --target-height=0..1
 */
#pragma once

#include <NP_HAL/NP_HAL.h>
#include <NP_Camera/NP_Camera.h>
#include <NP_Display/NP_Display.h>
#include <NP_DroneCAN/NP_DroneCAN.h>
#include <NP_NPU/NP_NPU.h>
#include <NP_ObjectDetect/NP_ObjectDetect.h>
#include <NP_Tracker/NP_Tracker.h>
#include <NP_Tracker/NP_FollowController.h>
#include <GCS_MAVLink/GCS.h>
#include <NP_SerialManager/NP_SerialManager.h>

#include "config.h"

class ObjectFollow : public NP_HAL::HAL::Callbacks {
public:
    void setup() override;
    void loop() override;

private:
    void track(const NP_ObjectDetect::Results &res, float dt);
    static void telemetry_thread(void *arg);
    void control_update();
    void update_stats();
    void print_help() const;

    NP_Camera camera;
    NP_NPU npu;
    NP_Display display;
    NP_ObjectDetect detector;
    NP_Tracker tracker;
    NP_FollowController controller;
    NP_SerialManager serial_manager;
#if HAL_GCS_ENABLED
    GCS gcs;
#endif
#if HAL_ENABLE_DRONECAN_DRIVERS
    NP_DroneCAN dronecan;
#endif

    int32_t follow_class = OBJECTFOLLOW_DEFAULT_CLASS;
    uint32_t locked_id;

    // vision -> guidance
    struct Shared {
        bool valid;                 // a locked, confirmed target
        uint32_t id;
        NP_FollowController::Target target;
        float x0, y0, x1, y1;       // box, 0..1 of the image
        uint32_t stamp_ms;
        uint32_t frames;
    };
    NP_HAL::Semaphore shared_sem;
    Shared shared;

    // guidance state (telemetry thread only)
    bool commanding;
    uint32_t last_control_ms;
    uint32_t last_status_ms;

    NP_ObjectDetect::Results results;
    uint8_t results_pkt[NP_ObjectDetect::Results::MAX_ENCODED_SIZE];

    bool ready;
    uint32_t max_frames;
    uint32_t frames;
    uint64_t last_frame_us;

    struct {
        uint32_t window_start_ms;
        uint64_t npu_us;
        uint64_t track_us;
        uint32_t locked_frames;
    } stats;
};
