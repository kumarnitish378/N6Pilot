/*
 * nn_stub.c - stand-in "model" so the whole pipeline runs without a real network.
 * Splits the input into a GRID x GRID grid and reports the brightest cell as one
 * detection. With `udp_sender.py --source synthetic` (a white square moving over
 * a dark background) the reported box should follow the square.
 */
#include "app_config.h"

#if NN_BACKEND == NN_BACKEND_STUB

#include "nn_backend.h"

#define GRID 7

int nn_init(void)          { return 0; }
const char *nn_name(void)  { return "stub (brightest-cell detector)"; }

int nn_run(const uint8_t *in, float *out, size_t out_cap)
{
    const int cw = NN_IN_W / GRID, ch = NN_IN_H / GRID;
    uint32_t best = 0;
    int bx = 0, by = 0;

    if (out_cap < 7) return -1;

    for (int gy = 0; gy < GRID; gy++) {
        for (int gx = 0; gx < GRID; gx++) {
            uint32_t sum = 0;
            for (int y = gy * ch; y < (gy + 1) * ch; y++) {
                const uint8_t *row = in + ((size_t)y * NN_IN_W + (size_t)gx * cw) * NN_IN_C;
                for (int i = 0; i < cw * NN_IN_C; i++) sum += row[i];
            }
            if (sum > best) { best = sum; bx = gx; by = gy; }
        }
    }

    out[0] = 1.0f;                                          /* one detection   */
    out[1] = 0.0f;                                          /* class           */
    out[2] = (float)best / (float)(cw * ch * NN_IN_C) / 255.0f;  /* score = mean brightness */
    out[3] = ((float)bx + 0.5f) / GRID;                     /* cx              */
    out[4] = ((float)by + 0.5f) / GRID;                     /* cy              */
    out[5] = 1.0f / GRID;                                   /* w               */
    out[6] = 1.0f / GRID;                                   /* h               */
    return 7;
}

#endif /* NN_BACKEND == NN_BACKEND_STUB */
