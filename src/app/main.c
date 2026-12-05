/*
 * main.c - application loop. Same code on PC and board; the macros in
 * app_config.h decide which frame source, display sink and NN backend are used.
 *
 * Host build: main() below calls app_run().
 * Board build: call app_run() from the CubeIDE main() after HAL/clock/memory init.
 */
#include <stdio.h>
#include "app_config.h"
#include "frame_source.h"
#include "display_sink.h"
#include "nn_backend.h"
#include "pipeline.h"
#include "platform.h"
#include "udp_proto.h"

static uint8_t   s_nn_in[NN_IN_W * NN_IN_H * NN_IN_C];
static float     s_nn_out[NN_OUT_FLOATS];
static results_t s_res;
static uint8_t   s_res_pkt[UDP_RESULT_HDR_SIZE + MAX_DETECTIONS * UDP_RESULT_DET_SIZE];

static void report_results(const results_t *r)
{
#if FRAME_SOURCE == FRAME_SRC_UDP
    size_t len = pipeline_encode_results(r, s_res_pkt, sizeof s_res_pkt);
    if (len) frame_source_udp_reply(s_res_pkt, len);
#else
    /* Camera input: no PC to reply to - log over UART instead. */
    for (int i = 0; i < r->count; i++)
        printf("frame %lu det %d cls=%u score=%.2f box=(%.0f,%.0f,%.0f,%.0f)\n",
               (unsigned long)r->frame_id, i, r->det[i].cls, r->det[i].score,
               r->det[i].x, r->det[i].y, r->det[i].w, r->det[i].h);
#endif
}

int app_run(void)
{
    printf("N6 vision app | source=%s | display=%s | nn=%s | input %dx%d\n",
           frame_source_name(), display_name(), nn_name(), NN_IN_W, NN_IN_H);

    if (frame_source_init() != 0) { printf("ERROR: frame source init failed\n"); return 1; }
    if (nn_init() != 0)            { printf("ERROR: nn init failed\n");           return 1; }
    if (display_init() != 0)       { printf("ERROR: display init failed\n");      return 1; }

#if FRAME_SOURCE == FRAME_SRC_UDP
    printf("Waiting for frames on UDP port %d ...\n", UDP_FRAME_PORT);
#endif

    unsigned long frames = 0;
    double t_pre = 0, t_nn = 0, t_post = 0, t_disp = 0;
    double t_window = plat_time_ms();
    int running = 1;

    while (running) {
        frame_t f;
        int r = frame_source_get(&f, FRAME_TIMEOUT_MS);
        if (r == 1) continue;                      /* timeout: keep waiting */
        if (r < 0) { printf("ERROR: frame source failed\n"); return 1; }

        double t0 = plat_time_ms();
        if (pipeline_preprocess(&f, s_nn_in) != 0) { frame_source_release(&f); continue; }
        double t1 = plat_time_ms();
        int n_out = nn_run(s_nn_in, s_nn_out, NN_OUT_FLOATS);
        double t2 = plat_time_ms();
        if (n_out < 0) { printf("ERROR: nn_run failed\n"); frame_source_release(&f); continue; }
        pipeline_postprocess(s_nn_out, n_out, &f, &s_res);
        double t3 = plat_time_ms();
#if DISPLAY_SINK != DISPLAY_NONE
        pipeline_draw(&f, &s_res, display_framebuffer());
        display_present(f.frame_id);
#endif
        double t4 = plat_time_ms();

        report_results(&s_res);
        frame_source_release(&f);

        t_pre += t1 - t0; t_nn += t2 - t1; t_post += t3 - t2; t_disp += t4 - t3;
        frames++;
        if (frames % APP_STATS_EVERY == 0) {
            double now = plat_time_ms();
            double k = 1.0 / APP_STATS_EVERY;
            printf("frames=%lu fps=%.1f | pre=%.2f nn=%.2f post=%.2f display=%.2f ms | dropped=%lu\n",
                   frames, APP_STATS_EVERY * 1000.0 / (now - t_window),
                   t_pre * k, t_nn * k, t_post * k, t_disp * k,
                   (unsigned long)frame_source_dropped());
            t_pre = t_nn = t_post = t_disp = 0;
            t_window = now;
        }
#if APP_MAX_FRAMES > 0
        if (frames >= APP_MAX_FRAMES) running = 0;
#endif
    }
    return 0;
}

#if defined(APP_HOST_BUILD)
int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    return app_run();
}
#endif
