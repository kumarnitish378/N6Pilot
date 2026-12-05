/*
 * pipeline.h - hardware-independent processing: pre-process, post-process,
 * drawing and result encoding. Identical on PC and board.
 */
#ifndef PIPELINE_H
#define PIPELINE_H

#include <stdint.h>
#include <stddef.h>
#include "app_config.h"
#include "frame_source.h"

typedef struct {
    uint16_t cls;
    float    score;
    float    x, y, w, h;     /* top-left + size, in source-frame pixels */
} detection_t;

typedef struct {
    uint32_t    frame_id;
    uint16_t    src_w, src_h;
    int         count;
    detection_t det[MAX_DETECTIONS];
} results_t;

/* Resize/convert the frame into the NN input tensor (RGB888, NN_IN_W x NN_IN_H). */
int    pipeline_preprocess(const frame_t *f, uint8_t *nn_in);

/* Decode nn_run() output into detections (postprocess.c, chosen by POSTPROC_TYPE). */
int    pipeline_postprocess(const float *out, int n_out, const frame_t *f, results_t *r);

/* Draw frame + boxes into an RGB565 DISPLAY_W x DISPLAY_H framebuffer. */
void   pipeline_draw(const frame_t *f, const results_t *r, uint16_t *fb);

/* Serialise results into a "N6RS" packet. Returns bytes written. */
size_t pipeline_encode_results(const results_t *r, uint8_t *buf, size_t cap);

#endif /* PIPELINE_H */
