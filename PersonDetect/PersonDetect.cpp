// SPDX-License-Identifier: GPL-3.0-or-later
#include "PersonDetect.h"

#include <NP_Math/NP_Math.h>

#include <stdlib.h>
#include <string.h>

const NP_HAL::HAL& hal = NP_HAL::get_HAL();

static const uint32_t box_colours[] = { 0x00FF00, 0xFF4040, 0x40A0FF, 0xFFDC00 };

void PersonDetect::print_help() const
{
    hal.console->printf(
        "PersonDetect options:\n"
        "  --camera=udp|testpattern|dcmipp  --npu=sitl|stub|neuralart  --display=udp|ltdc|none\n"
        "  --model=NAME  --camera-port=N  --npu-server=IP:PORT  --display-to=IP:PORT\n"
        "  --mavlink-to=IP:PORT|none  --sysid=N  --max-frames=N\nmodels:\n");
    for (uint8_t i = 0; i < NP_ObjectDetect::num_models(); i++) {
        const NP_ObjectDetect::Model *m = NP_ObjectDetect::get_model(i);
        hal.console->printf("  %-16s %s\n", m->name, m->description);
    }
}

void PersonDetect::setup()
{
    hal.console->printf("N6Pilot PersonDetect on %s\n", HAL_BOARD_NAME);
    if (hal.util->get_option("help") != nullptr) {
        print_help();
        exit(0);
    }

    // ---- choose backends: command line (SITL) or build defaults ----
    const char *opt = hal.util->get_option("npu");
    const NP_NPU::Type npu_type = opt ? NP_NPU::type_from_name(opt) : NP_NPU::default_type();
    opt = hal.util->get_option("camera");
    const NP_Camera::Type cam_type = opt ? NP_Camera::type_from_name(opt) : NP_Camera::default_type();
    opt = hal.util->get_option("display");
    const NP_Display::Type disp_type = opt ? NP_Display::type_from_name(opt) : NP_Display::default_type();

    // the stub NPU only understands the stub model
    const char *model_name = hal.util->get_option("model");
    if (model_name == nullptr) {
        model_name = npu_type == NP_NPU::Type::STUB ? "stub" : PERSONDETECT_DEFAULT_MODEL;
    }
    const NP_ObjectDetect::Model *model = NP_ObjectDetect::find_model(model_name);
    if (model == nullptr) {
        hal.console->printf("ERROR: unknown model '%s' (--help lists them)\n", model_name);
        return;
    }
    detector.set_model(*model);

    // ---- bring up the pipeline: NPU first, the camera writes into its input ----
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
    dronecan.init("org.n6pilot.persondetect");
#endif
    // from here on only the telemetry thread uses gcs / dronecan
    if (!hal.scheduler->thread_create(telemetry_thread, this, "telem", PERSONDETECT_TELEM_STACK,
                                      NP_HAL::Scheduler::Priority::LOW)) {
        hal.console->printf("ERROR: cannot start the telemetry thread\n");
        return;
    }

    opt = hal.util->get_option("max-frames");
    max_frames = opt ? uint32_t(atoi(opt)) : 0;

    hal.console->printf("model=%s (%ux%u) camera=%s npu=%s display=%s\n", model->name,
                        unsigned(model->in_width), unsigned(model->in_height),
                        camera.name(), npu.name(), display.name());
    stats.window_start_ms = NP_HAL::millis();
    ready = true;
}

void PersonDetect::loop()
{
    if (!ready) {
        hal.scheduler->delay(1000);
        return;
    }

    const uint64_t t0 = NP_HAL::micros64();
    NP_Camera::Frame frame;
    if (!camera.get_frame(frame, PERSONDETECT_FRAME_TIMEOUT_MS)) {
        return;
    }
    const uint64_t t1 = NP_HAL::micros64();

    // NPU runs while the CPU / DMA2D draws the frame
    if (!npu.start()) {
        camera.release();
        return;
    }
    display.draw_image(frame.image);
    const uint64_t t2 = NP_HAL::micros64();
    if (!npu.wait(PERSONDETECT_NPU_TIMEOUT_MS)) {
        camera.release();
        return;
    }
    const uint64_t t3 = NP_HAL::micros64();

    NP_NPU_Output outs[NP_NPU_MAX_OUTPUTS];
    const uint8_t nout = MIN(npu.num_outputs(), uint8_t(NP_NPU_MAX_OUTPUTS));
    for (uint8_t i = 0; i < nout; i++) {
        outs[i] = npu.output(i);
    }
    detector.decode(outs, nout, frame.frame_id,
                    frame.image.width, frame.image.height, results);
    const uint64_t t4 = NP_HAL::micros64();

    if (display.enabled()) {
        const float sx = float(NP_Display::WIDTH) / frame.image.width;
        const float sy = float(NP_Display::HEIGHT) / frame.image.height;
        for (uint16_t i = 0; i < results.count; i++) {
            const NP_ObjectDetect::Detection &d = results.det[i];
            display.draw_box(int32_t(d.x * sx), int32_t(d.y * sy), int32_t(d.w * sx), int32_t(d.h * sy),
                             box_colours[d.cls % ARRAY_SIZE(box_colours)]);
        }
        display.present(frame.frame_id);
    }
    const uint64_t t5 = NP_HAL::micros64();

    report(results);
    camera.release();

    stats.capture_us += t1 - t0;
    stats.npu_us += t3 - t1;                    // includes the overlapped display blit
    stats.display_us += (t2 - t1) + (t5 - t4);
    stats.post_us += t4 - t3;
    frames++;
    update_stats();

    if (max_frames != 0 && frames >= max_frames) {
        hal.console->printf("done: %u frames\n", unsigned(frames));
        exit(0);
    }
}

void PersonDetect::report(const NP_ObjectDetect::Results &res)
{
    // back to the frame's sender (UDP camera); on a real camera, log the boxes
    const size_t len = res.encode(results_pkt, sizeof(results_pkt));
    if (!(len != 0 && camera.send_reply(results_pkt, len))) {
        for (uint16_t i = 0; i < res.count; i++) {
            const NP_ObjectDetect::Detection &d = res.det[i];
            hal.console->printf("frame %u: %s %.2f at (%d,%d %dx%d)\n", unsigned(res.frame_id),
                                detector.class_name(d.cls), double(d.score),
                                int(d.x), int(d.y), int(d.w), int(d.h));
        }
    }

    Telemetry t {true, res.count, 0, 0, 0, 0};
    if (res.count > 0) {
        const NP_ObjectDetect::Detection &d = res.det[0];       // highest score
        t.x0 = d.x / res.src_width;
        t.y0 = d.y / res.src_height;
        t.x1 = (d.x + d.w) / res.src_width;
        t.y1 = (d.y + d.h) / res.src_height;
    }
    WITH_SEMAPHORE(telem_sem);
    telem = t;
}

void PersonDetect::telemetry_thread(void *arg)
{
    PersonDetect *self = static_cast<PersonDetect *>(arg);
    for (;;) {
        self->telemetry_update();
        hal.scheduler->delay(PERSONDETECT_TELEM_PERIOD_MS);
    }
}

// telemetry thread: links to the flight controller, and the latest detections
void PersonDetect::telemetry_update()
{
#if HAL_GCS_ENABLED
    gcs.update();
#endif
#if HAL_ENABLE_DRONECAN_DRIVERS
    dronecan.update();
#endif
    Telemetry t;
    {
        WITH_SEMAPHORE(telem_sem);
        t = telem;
        telem.fresh = false;
    }
    if (!t.fresh) {
        return;
    }
#if HAL_GCS_ENABLED
    gcs.send_named_value_int("DET_CNT", t.count);
    gcs.send_tracking_image_status(t.count > 0, t.x0, t.y0, t.x1, t.y1);
#endif
#if HAL_ENABLE_DRONECAN_DRIVERS
    dronecan.send_key_value("DET_CNT", float(t.count));
#endif
}

void PersonDetect::update_stats()
{
    if (frames % PERSONDETECT_STATS_EVERY != 0) {
        return;
    }
    const uint32_t now = NP_HAL::millis();
    const float k = 1.0f / (PERSONDETECT_STATS_EVERY * 1000.0f);
    const float fps = PERSONDETECT_STATS_EVERY * 1000.0f / float(MAX<uint32_t>(now - stats.window_start_ms, 1U));
    hal.console->printf("frames=%u fps=%.1f | capture=%.2f npu=%.2f post=%.2f display=%.2f ms | dropped=%u\n",
                        unsigned(frames), double(fps),
                        double(stats.capture_us * k), double(stats.npu_us * k),
                        double(stats.post_us * k), double(stats.display_us * k),
                        unsigned(camera.dropped()));
    stats = {};
    stats.window_start_ms = now;
}

static PersonDetect persondetect;

NP_HAL_MAIN_CALLBACKS(&persondetect);
