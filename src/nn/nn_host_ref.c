/*
 * nn_host_ref.c - runs the real model on the PC through tools/nn_server.py.
 *
 * nn_run() sends the NN input tensor (NN_IN_W x NN_IN_H x 3, uint8) to the
 * server over UDP and waits for the raw float32 output tensors, laid out
 * exactly as the board's NPU backend will deliver them. Post-processing stays
 * in C (postprocess.c), so it is the same code that runs on the STM32N6.
 */
#include "app_config.h"

#if NN_BACKEND == NN_BACKEND_HOST_REF

#include <stdio.h>
#include <string.h>
#include "nn_backend.h"
#include "net_udp.h"
#include "platform.h"
#include "udp_chunk.h"

static int         s_sock = -1;
static net_addr_t  s_srv;
static uint32_t    s_req_id;
static int         s_warned;
static uint8_t     s_rx[UDP_FRAME_HDR_SIZE + UDP_MAX_PAYLOAD];
static uint8_t     s_out_bytes[NN_OUT_FLOATS * 4];
static udp_reasm_t s_reasm;

int nn_init(void)
{
    udp_reasm_init(&s_reasm, s_out_bytes, sizeof s_out_bytes);
    s_sock = net_udp_open(0);
    if (s_sock < 0) return -1;
    return net_addr_from_string(NN_SERVER_HOST, NN_SERVER_PORT, &s_srv);
}

const char *nn_name(void) { return MODEL_NAME " via nn_server.py"; }

int nn_run(const uint8_t *in, float *out, size_t out_cap)
{
    if (out_cap < NN_OUT_FLOATS) return -1;

    s_req_id++;
    if (udp_send_chunked(s_sock, &s_srv, s_req_id, NN_IN_W, NN_IN_H, PIX_RGB888,
                         in, NN_IN_W * NN_IN_H * NN_IN_C) != 0)
        return -1;

    double deadline = plat_time_ms() + NN_SERVER_TIMEOUT_MS;
    for (;;) {
        double left = deadline - plat_time_ms();
        if (left <= 0) {
            if (!s_warned) {
                printf("ERROR: no reply from nn_server.py on %s:%d - is it running?\n",
                       NN_SERVER_HOST, NN_SERVER_PORT);
                s_warned = 1;
            }
            return -1;
        }
        net_addr_t from;
        int n = net_udp_recv(s_sock, s_rx, sizeof s_rx, &from, (uint32_t)left + 1u);
        if (n < 0) return -1;
        if (n == 0) continue;
        if (!udp_reasm_feed(&s_reasm, s_rx, (size_t)n, &from)) continue;
        if (s_reasm.done_id != s_req_id) continue;          /* late reply */

        if (s_reasm.fmt != PIX_F32 || s_reasm.total != sizeof s_out_bytes) {
            printf("ERROR: nn_server returned %lu bytes, expected %lu - model mismatch?\n",
                   (unsigned long)s_reasm.total, (unsigned long)sizeof s_out_bytes);
            return -1;
        }
        s_warned = 0;
        memcpy(out, s_out_bytes, sizeof s_out_bytes);       /* float32 LE on both sides */
        return NN_OUT_FLOATS;
    }
}

#endif /* NN_BACKEND == NN_BACKEND_HOST_REF */
