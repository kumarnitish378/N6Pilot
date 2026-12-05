/*
 * model_config.h - per-model constants, selected by NN_MODEL (app_config.h).
 * Included from app_config.h; do not include directly.
 *
 * To add a model: add a MODEL_* id in app_config.h, a block here, and (if its
 * output layout is new) a decoder in src/app/postprocess.c.
 */
#ifndef MODEL_CONFIG_H
#define MODEL_CONFIG_H

#define POSTPROC_STUB      0   /* out[0]=n, then n x {cls,score,cx,cy,w,h}     */
#define POSTPROC_ST_YOLOX  1   /* ST YOLOX heads, see postprocess.c            */

#if NN_MODEL == MODEL_STUB_BRIGHTEST
  #define MODEL_NAME          "stub (brightest-cell detector)"
  #define NN_IN_W             224
  #define NN_IN_H             224
  #define NN_IN_C             3
  #define NN_OUT_FLOATS       7
  #define NN_NB_CLASSES       1
  #define NN_CLASS_NAMES      { "bright" }
  #define NN_CONF_THRESHOLD   0.30f
  #define NN_IOU_THRESHOLD    0.50f
  #define POSTPROC_TYPE       POSTPROC_STUB

#elif NN_MODEL == MODEL_ST_YOLOXN_256
  /* ST Model Zoo: object_detection/st_yoloxn/.../coco_2017_person/
     st_yoloxn_d033_w025_256_int8.tflite  (get it with tools/get_assets.py)
     Input : 256x256x3 uint8 RGB, scale 1/255 is inside the model,
             resize "fit" (stretch) as in training.
     Output: 3 float32 heads [H,W,5+classes] for strides 8/16/32
             -> concatenated largest grid first: 32x32, 16x16, 8x8.
     ST reference on STM32N6570-DK: 9.42 ms/inference, 624 KB RAM, 885 KB weights. */
  #define MODEL_NAME          "st_yoloxn_d033_w025_256 (person)"
  #define NN_IN_W             256
  #define NN_IN_H             256
  #define NN_IN_C             3
  #define NN_NB_CLASSES       1
  #define NN_CLASS_NAMES      { "person" }
  #define NN_CONF_THRESHOLD   0.50f
  #define NN_IOU_THRESHOLD    0.50f
  #define POSTPROC_TYPE       POSTPROC_ST_YOLOX
  #define YOLOX_NB_LEVELS     3
  #define YOLOX_STRIDES       { 8, 16, 32 }
  #define YOLOX_ANCHOR_W      0.5f   /* st_yoloxn default anchor, normalised */
  #define YOLOX_ANCHOR_H      0.5f
  #define YOLOX_NB_CELLS      ((NN_IN_W / 8) * (NN_IN_H / 8) + (NN_IN_W / 16) * (NN_IN_H / 16) + \
                               (NN_IN_W / 32) * (NN_IN_H / 32))
  #define NN_OUT_FLOATS       (YOLOX_NB_CELLS * (5 + NN_NB_CLASSES))

#else
  #error "Unknown NN_MODEL"
#endif

#endif /* MODEL_CONFIG_H */
