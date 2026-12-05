/*
 * postprocess.c - decode nn_run() output into detections (pipeline_postprocess).
 * Selected by POSTPROC_TYPE in model_config.h. Hardware-independent: the same
 * code runs on the PC and on the STM32N6.
 */
#include <math.h>
#include <stdlib.h>
#include "pipeline.h"

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* Normalised (0..1) corner box -> detection in source-frame pixels. */
static void add_detection(results_t *r, const frame_t *f, int cls, float score,
                          float x0, float y0, float x1, float y1)
{
    if (r->count >= MAX_DETECTIONS) return;
    x0 = clampf(x0, 0.0f, 1.0f); y0 = clampf(y0, 0.0f, 1.0f);
    x1 = clampf(x1, 0.0f, 1.0f); y1 = clampf(y1, 0.0f, 1.0f);
    detection_t *d = &r->det[r->count++];
    d->cls = (uint16_t)cls;
    d->score = score;
    d->x = x0 * f->w;
    d->y = y0 * f->h;
    d->w = (x1 - x0) * f->w;
    d->h = (y1 - y0) * f->h;
}

#if POSTPROC_TYPE == POSTPROC_STUB
/* ------------------------------------------------------------------------- */
/* Stub layout: out[0] = n, then n x {cls, score, cx, cy, w, h} (0..1)         */
/* ------------------------------------------------------------------------- */
static void decode(const float *out, int n_out, const frame_t *f, results_t *r)
{
    if (n_out < 1) return;
    int n = (int)out[0];
    if (n > (n_out - 1) / 6) n = (n_out - 1) / 6;
    for (int i = 0; i < n; i++) {
        const float *d = out + 1 + i * 6;
        if (d[1] < NN_CONF_THRESHOLD) continue;
        add_detection(r, f, (int)d[0], d[1], d[2] - d[4] / 2, d[3] - d[5] / 2,
                      d[2] + d[4] / 2, d[3] + d[5] / 2);
    }
}

#elif POSTPROC_TYPE == POSTPROC_ST_YOLOX
/* ------------------------------------------------------------------------- */
/* ST YOLOX (st_yoloxn). Matches ST Model Zoo decode_yolo_predictions():        */
/*   per level, per cell [tx, ty, tw, th, obj, cls...] (raw logits)            */
/*   cx = (col + sigmoid(tx)) / W        cy = (row + sigmoid(ty)) / H          */
/*   w  = anchor_w * exp(tw)             h  = anchor_h * exp(th)   (normalised) */
/*   score = sigmoid(obj) * softmax(cls)  (= sigmoid(obj) for one class)       */
/* then class-wise greedy NMS.                                                 */
/* ------------------------------------------------------------------------- */
typedef struct { float x0, y0, x1, y1, score; int cls; int idx; } cand_t;

static cand_t s_cand[YOLOX_NB_CELLS];

static float sigmoidf(float x) { return 1.0f / (1.0f + expf(-x)); }

/* Highest score first; equal scores keep scan order (qsort is not stable),
   so results match the Python reference exactly. */
static int cmp_score_desc(const void *a, const void *b)
{
    const cand_t *ca = (const cand_t *)a, *cb = (const cand_t *)b;
    if (ca->score != cb->score) return (ca->score < cb->score) - (ca->score > cb->score);
    return (ca->idx > cb->idx) - (ca->idx < cb->idx);
}

static float iou(const cand_t *a, const cand_t *b)
{
    float ix = fminf(a->x1, b->x1) - fmaxf(a->x0, b->x0);
    float iy = fminf(a->y1, b->y1) - fmaxf(a->y0, b->y0);
    if (ix <= 0 || iy <= 0) return 0;
    float inter = ix * iy;
    float uni = (a->x1 - a->x0) * (a->y1 - a->y0) + (b->x1 - b->x0) * (b->y1 - b->y0) - inter;
    return uni > 0 ? inter / uni : 0;
}

static void decode(const float *out, int n_out, const frame_t *f, results_t *r)
{
    static const int strides[YOLOX_NB_LEVELS] = YOLOX_STRIDES;
    const int attrs = 5 + NN_NB_CLASSES;
    /* objectness logit threshold: sigmoid(x) >= T  <=>  x >= -ln(1/T - 1) */
    const float obj_logit_th = -logf(1.0f / NN_CONF_THRESHOLD - 1.0f);
    int nc = 0;
    const float *p = out;

    if (n_out < NN_OUT_FLOATS) return;

    for (int lvl = 0; lvl < YOLOX_NB_LEVELS; lvl++) {          /* 32x32, 16x16, 8x8 */
        const int gw = NN_IN_W / strides[lvl], gh = NN_IN_H / strides[lvl];
        for (int row = 0; row < gh; row++) {
            for (int col = 0; col < gw; col++, p += attrs) {
                int cls = 0;
#if NN_NB_CLASSES == 1
                if (p[4] < obj_logit_th) continue;                 /* fast reject */
                float score = sigmoidf(p[4]);
#else
                float score = sigmoidf(p[4]);
                float mx = p[5], sum = 0;
                for (int c = 1; c < NN_NB_CLASSES; c++) if (p[5 + c] > mx) { mx = p[5 + c]; cls = c; }
                for (int c = 0; c < NN_NB_CLASSES; c++) sum += expf(p[5 + c] - mx);
                score *= 1.0f / sum;                               /* softmax of best class */
                (void)obj_logit_th;
#endif
                if (score < NN_CONF_THRESHOLD) continue;
                float cx = (col + sigmoidf(p[0])) / gw;
                float cy = (row + sigmoidf(p[1])) / gh;
                float w = YOLOX_ANCHOR_W * expf(p[2]);
                float h = YOLOX_ANCHOR_H * expf(p[3]);
                cand_t *c = &s_cand[nc++];
                c->x0 = cx - w / 2; c->y0 = cy - h / 2;
                c->x1 = cx + w / 2; c->y1 = cy + h / 2;
                c->score = score;
                c->cls = cls;
                c->idx = nc - 1;
            }
        }
    }

    qsort(s_cand, (size_t)nc, sizeof s_cand[0], cmp_score_desc);
    for (int i = 0; i < nc; i++) {
        if (s_cand[i].score <= 0) continue;                    /* suppressed */
        add_detection(r, f, s_cand[i].cls, s_cand[i].score,
                      s_cand[i].x0, s_cand[i].y0, s_cand[i].x1, s_cand[i].y1);
        for (int j = i + 1; j < nc; j++)
            if (s_cand[j].cls == s_cand[i].cls && iou(&s_cand[i], &s_cand[j]) > NN_IOU_THRESHOLD)
                s_cand[j].score = 0;
    }
}

#else
#error "Unknown POSTPROC_TYPE"
#endif

int pipeline_postprocess(const float *out, int n_out, const frame_t *f, results_t *r)
{
    r->frame_id = f->frame_id;
    r->src_w = f->w;
    r->src_h = f->h;
    r->count = 0;
    decode(out, n_out, f, r);
    return r->count;
}
