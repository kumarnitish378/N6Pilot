// SPDX-License-Identifier: GPL-3.0-or-later
#include "ObjectFollow.h"

#include <NP_Math/NP_Math.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const NP_HAL::HAL& hal = NP_HAL::get_HAL();

static constexpr uint32_t COLOUR_TARGET = 0xFF2020;
static constexpr uint32_t COLOUR_TRACK = 0x00FF00;
static constexpr uint8_t SEVERITY_INFO = 6;         // MAV_SEVERITY_INFO

void ObjectFollow::print_help() const
{
    hal.console->printf(
        "ObjectFollow options:\n"
        "  --camera=udp|testpattern|dcmipp  --npu=sitl|stub|neuralart  --display=udp|ltdc|none\n"
        "  --model=NAME  --class=N (-1: any)  --target-height=0..1 (wanted box height)\n"
        "  --camera-port=N  --npu-server=IP:PORT  --display-to=IP:PORT\n"
        "  --mavlink-to=IP:PORT|none  --sysid=N  --max-frames=N\n");
}

void ObjectFollow::setup()
{
    hal.console->printf("N6Pilot ObjectFollow on %s\n", HAL_BOARD_NAME);
    if (hal.util->get_option("help") != nullptr) {
        print_help();
        exit(0);
    }

    const char *opt = hal.util->get_option("npu");
    const NP_NPU::Type npu_type = opt ? NP_NPU::type_from_name(opt) : NP_NPU::default_type();
    opt = hal.util->get_option("camera");
    const NP_Camera::Type cam_type = opt ? NP_Camera::type_from_name(opt) : NP_Camera::default_type();
    opt = hal.util->get_option("display");
    const NP_Display::Type disp_type = opt ? NP_Display::type_from_name(opt) : NP_Display::default_type();

    const char *model_name = hal.util->get_option("model");
    if (model_name == nullptr) {
        model_name = npu_type == NP_NPU::Type::STUB ? "stub" : OBJECTFOLLOW_DEFAULT_MODEL;
    }
    const NP_ObjectDetect::Model *model = NP_ObjectDetect::find_model(model_name);
    if (model == nullptr) {
        hal.console->printf("ERROR: unknown model '%s'\n", model_name);
        return;
    }
    detector.set_model(*model);

    opt = hal.util->get_option("class");
    if (opt != nullptr) {
        follow_class = atoi(opt);
    }
    opt = hal.util->get_option("target-height");
    if (opt != nullptr) {
        controller.params().target_height = constrain_float(float(atof(opt)), 0.05f, 0.95f);
    }

    const NP_NPU::ModelIO io {model->in_width, model->in_height, model->in_format, model->output_elements()};
    if (!npu.init(npu_type, io)) {
        hal.console->printf("ERROR: NPU init failed\n");
        return;
    }
    if (!camera.init(cam_type, npu.input_image())) {
        hal.console->printf("ERROR: camera init failed\n");
        return;
    }
    if (!display.init(disp_type)) {
        hal.console->printf("ERROR: display init failed\n");
        return;
    }
    serial_manager.init();
#if HAL_GCS_ENABLED
    gcs.init();
#endif
#if HAL_ENABLE_DRONECAN_DRIVERS
    dronecan.init("org.n6pilot.objectfollow");
#endif
    if (!hal.scheduler->thread_create(telemetry_thread, this, "follow", OBJECTFOLLOW_TELEM_STACK,
                                      NP_HAL::Scheduler::Priority::LOW)) {
        hal.console->printf("ERROR: cannot start the guidance thread\n");
        return;
    }

    opt = hal.util->get_option("max-frames");
    max_frames = opt ? uint32_t(atoi(opt)) : 0;

    hal.console->printf("model=%s class=%d target-height=%.2f camera=%s npu=%s display=%s\n",
                        model->name, int(follow_class), double(controller.params().target_height),
                        camera.name(), npu.name(), display.name());
    stats.window_start_ms = NP_HAL::millis();
    last_frame_us = NP_HAL::micros64();
    ready = true;
}

void ObjectFollow::loop()
{
    if (!ready) {
        hal.scheduler->delay(1000);
        return;
    }
    NP_Camera::Frame frame;
    if (!camera.get_frame(frame, OBJECTFOLLOW_FRAME_TIMEOUT_MS)) {
        return;
    }
    const uint64_t t0 = NP_HAL::micros64();
    if (!npu.start()) {
        camera.release();
        return;
    }
    display.draw_image(frame.image);
    if (!npu.wait(OBJECTFOLLOW_NPU_TIMEOUT_MS)) {
        camera.release();
        return;
    }
    const uint64_t t1 = NP_HAL::micros64();

    NP_NPU_Output outs[NP_NPU_MAX_OUTPUTS];
    const uint8_t nout = MIN(npu.num_outputs(), uint8_t(NP_NPU_MAX_OUTPUTS));
    for (uint8_t i = 0; i < nout; i++) {
        outs[i] = npu.output(i);
    }
    detector.decode(outs, nout, frame.frame_id, frame.image.width, frame.image.height, results);

    const float dt = float(t1 - last_frame_us) * 1e-6f;
    last_frame_us = t1;
    track(results, dt);
    const uint64_t t2 = NP_HAL::micros64();

    if (display.enabled()) {
        const float sx = float(NP_Display::WIDTH) / frame.image.width;
        const float sy = float(NP_Display::HEIGHT) / frame.image.height;
        for (const NP_Tracker::Track &t : tracker) {
            const NP_Tracker::Box b = t.box();
            const bool target = t.id == locked_id;
            display.draw_box(int32_t(b.x * sx), int32_t(b.y * sy), int32_t(b.w * sx), int32_t(b.h * sy),
                             target ? COLOUR_TARGET : COLOUR_TRACK, target ? 4 : 2);
        }
        display.present(frame.frame_id);
    }

    // detections back to the UDP frame sender (SITL tooling draws them)
    const size_t len = results.encode(results_pkt, sizeof(results_pkt));
    if (len != 0) {
        camera.send_reply(results_pkt, len);
    }
    camera.release();

    stats.npu_us += t1 - t0;
    stats.track_us += t2 - t1;
    frames++;
    update_stats();
    if (max_frames != 0 && frames >= max_frames) {
        hal.console->printf("done: %u frames\n", unsigned(frames));
        exit(0);
    }
}

// tracker update and target lock (vision thread)
void ObjectFollow::track(const NP_ObjectDetect::Results &res, float dt)
{
    NP_Tracker::Box boxes[NP_OBJECTDETECT_MAX_DETECTIONS];
    uint16_t n = 0;
    for (uint16_t i = 0; i < res.count && n < ARRAY_SIZE(boxes); i++) {
        const NP_ObjectDetect::Detection &d = res.det[i];
        if (follow_class >= 0 && d.cls != uint16_t(follow_class)) {
            continue;
        }
        boxes[n++] = NP_Tracker::Box{d.x, d.y, d.w, d.h, d.cls, d.score};
    }
    tracker.update(boxes, n, dt);

    // keep the locked track while it lives; otherwise lock the most prominent one
    const NP_Tracker::Track *target = tracker.find(locked_id);
    if (target == nullptr || !target->confirmed) {
        float best = 0.0f;
        target = nullptr;
        for (const NP_Tracker::Track &t : tracker) {
            const float v = t.score * t.w * t.h;
            if (t.misses == 0 && v > best) {
                best = v;
                target = &t;
            }
        }
        const uint32_t id = target ? target->id : 0;
        if (id != locked_id) {
            if (id != 0) {
                hal.console->printf("frame %u: locked target %u\n", unsigned(res.frame_id), unsigned(id));
            } else {
                hal.console->printf("frame %u: target %u lost\n", unsigned(res.frame_id), unsigned(locked_id));
            }
            locked_id = id;
        }
    }

    Shared s {};
    s.stamp_ms = NP_HAL::millis();
    s.frames = frames;
    if (target != nullptr && res.src_width > 0 && res.src_height > 0) {
        const float iw = 1.0f / res.src_width, ih = 1.0f / res.src_height;
        s.valid = true;
        s.id = target->id;
        s.target = NP_FollowController::Target{target->cx * iw, target->cy * ih, target->h * ih};
        s.x0 = constrain_float((target->cx - target->w * 0.5f) * iw, 0.0f, 1.0f);
        s.y0 = constrain_float((target->cy - target->h * 0.5f) * ih, 0.0f, 1.0f);
        s.x1 = constrain_float((target->cx + target->w * 0.5f) * iw, 0.0f, 1.0f);
        s.y1 = constrain_float((target->cy + target->h * 0.5f) * ih, 0.0f, 1.0f);
        stats.locked_frames++;
    }
    WITH_SEMAPHORE(shared_sem);
    shared = s;
}

void ObjectFollow::telemetry_thread(void *arg)
{
    ObjectFollow *self = static_cast<ObjectFollow *>(arg);
    for (;;) {
        self->control_update();
        hal.scheduler->delay(OBJECTFOLLOW_CONTROL_PERIOD_MS);
    }
}

// guidance thread: links, follow controller, commands to the autopilot
void ObjectFollow::control_update()
{
#if HAL_GCS_ENABLED
    gcs.update();
#endif
#if HAL_ENABLE_DRONECAN_DRIVERS
    dronecan.update();
#endif
    const uint32_t now = NP_HAL::millis();
    Shared s;
    {
        WITH_SEMAPHORE(shared_sem);
        s = shared;
    }
    const bool have_target = s.valid && now - s.stamp_ms < OBJECTFOLLOW_TARGET_TIMEOUT_MS;
    const float dt = last_control_ms ? float(now - last_control_ms) * 0.001f : 0.0f;
    last_control_ms = now;

#if HAL_GCS_ENABLED
    const GCS::Vehicle &v = gcs.vehicle();
    const bool allowed = v.seen && v.armed && v.guided &&
                         now - v.last_heartbeat_ms < OBJECTFOLLOW_HEARTBEAT_TIMEOUT_MS;
    if (allowed != commanding) {
        commanding = allowed;
        gcs.send_text(SEVERITY_INFO, allowed ? "ObjectFollow: guiding" : "ObjectFollow: not guiding");
        hal.console->printf("guidance %s (vehicle seen=%d armed=%d guided=%d)\n", allowed ? "ON" : "OFF",
                            int(v.seen), int(v.armed), int(v.guided));
        controller.reset();         // every guided session starts from rest and ramps up
    }
    const NP_FollowController::Command &cmd = controller.update(have_target ? &s.target : nullptr, dt);
    if (allowed) {
        gcs.send_velocity_body(cmd.vx, cmd.vy, cmd.vz, cmd.yaw_rate);
    }
    // status for the GCS at 5 Hz
    if (now - last_status_ms >= 200) {
        last_status_ms = now;
        gcs.send_tracking_image_status(have_target, s.x0, s.y0, s.x1, s.y1);
        gcs.send_named_value_float("FOL_ID", have_target ? float(s.id) : 0.0f);
        gcs.send_named_value_float("FOL_VX", cmd.vx);
        gcs.send_named_value_float("FOL_YAWR", cmd.yaw_rate);
    }
#else
    controller.update(have_target ? &s.target : nullptr, dt);
#endif
}

void ObjectFollow::update_stats()
{
    if (frames % OBJECTFOLLOW_STATS_EVERY != 0) {
        return;
    }
    const uint32_t now = NP_HAL::millis();
    const float k = 1.0f / (OBJECTFOLLOW_STATS_EVERY * 1000.0f);
    const float fps = OBJECTFOLLOW_STATS_EVERY * 1000.0f / float(MAX<uint32_t>(now - stats.window_start_ms, 1U));
    const NP_FollowController::Command c = controller.command();
    hal.console->printf("frames=%u fps=%.1f | npu=%.2f track=%.3f ms | tracks=%u target=%u locked %u%% | "
                        "cmd vx=%.2f yaw=%.2f%s\n",
                        unsigned(frames), double(fps), double(stats.npu_us * k), double(stats.track_us * k),
                        unsigned(tracker.count_confirmed()), unsigned(locked_id),
                        unsigned(stats.locked_frames * 100U / OBJECTFOLLOW_STATS_EVERY),
                        double(c.vx), double(c.yaw_rate), commanding ? " (sent)" : "");
    stats = {};
    stats.window_start_ms = now;
}

static ObjectFollow objectfollow;

NP_HAL_MAIN_CALLBACKS(&objectfollow);
