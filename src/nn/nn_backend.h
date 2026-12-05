/*
 * nn_backend.h - one interface for every inference backend (stub, PC reference, NPU).
 *
 * Input : NN_IN_W x NN_IN_H x NN_IN_C uint8 (RGB, row-major)
 * Output: floats (dequantized). The layout is model-specific and is decoded by
 *         pipeline_postprocess(). The stub uses:
 *           out[0] = n, then n x {cls, score, cx, cy, w, h} normalised 0..1
 */
#ifndef NN_BACKEND_H
#define NN_BACKEND_H

#include <stdint.h>
#include <stddef.h>

int nn_init(void);
/* Returns the number of floats written to out, or -1 on error. */
int nn_run(const uint8_t *in, float *out, size_t out_cap);
const char *nn_name(void);

#endif /* NN_BACKEND_H */
