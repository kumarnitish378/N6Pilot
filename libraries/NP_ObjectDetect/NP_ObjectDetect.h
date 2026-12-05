// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_ObjectDetect: model descriptions and decoding of NPU outputs into
  detections. Hardware independent: the same decode runs in SITL and on the
  STM32N6.

  To add a model: add an entry to NP_ObjectDetect_Models.cpp and, if its
  output layout is new, a Decoder and a decode_*() function.
 */
#pragma once

#include <NP_Common/NP_Common.h>
#include <NP_HAL/NP_HAL.h>
#include <NP_NPU/NP_NPU_Tensor.h>

#ifndef NP_OBJECTDETECT_MAX_DETECTIONS
#define NP_OBJECTDETECT_MAX_DETECTIONS 32
#endif

#ifndef NP_OBJECTDETECT_MAX_CANDIDATES
#define NP_OBJECTDETECT_MAX_CANDIDATES 2048
#endif

class NP_ObjectDetect {
public:
    enum class Decoder : uint8_t {
        STUB     = 0,   // out[0] = n, then n x {cls, score, cx, cy, w, h}
        ST_YOLOX = 1,   // ST Model Zoo st_yolox heads, largest grid first
    };

    struct Model {
        const char *name;           // --model=<name>
        const char *description;
        const char *file;           // model file under models/, nullptr if none
        uint16_t in_width;
        uint16_t in_height;
        NP_HAL::PixelFormat in_format;
        Decoder decoder;
        uint8_t nb_classes;
        const char * const *class_names;
        float conf_threshold;
        float iou_threshold;
        // ST_YOLOX
        uint8_t nb_levels;
        uint8_t strides[4];         // largest grid (smallest stride) first
        float anchor_w;             // normalized
        float anchor_h;
        uint32_t stub_elements;     // STUB

        uint32_t output_elements() const;
    };

    struct Detection {
        uint16_t cls;
        float score;
        float x, y, w, h;           // pixels of the source image
    };

    struct Results {
        uint32_t frame_id;
        uint16_t src_width;
        uint16_t src_height;
        uint16_t count;
        Detection det[NP_OBJECTDETECT_MAX_DETECTIONS];

        // "N6RS" results packet (see Tools/vision/n6proto.py); bytes written, 0 if cap too small
        size_t encode(uint8_t *buf, size_t cap) const;
        static constexpr size_t MAX_ENCODED_SIZE = 12 + 12 * NP_OBJECTDETECT_MAX_DETECTIONS;
    };

    static const Model *find_model(const char *name);
    static const Model *get_model(uint8_t i);
    static uint8_t num_models();

    void set_model(const Model &model) { _model = &model; }
    const Model *model() const { return _model; }

    /*
      Decode NPU outputs; returns the number of detections. ST_YOLOX takes
      either one tensor with all heads concatenated (largest grid first, as
      nn_server.py sends) or one tensor per head in any order (Neural-ART).
     */
    uint16_t decode(const NP_NPU_Output *outs, uint8_t n, uint32_t frame_id,
                    uint16_t src_width, uint16_t src_height, Results &res);

    const char *class_name(uint16_t cls) const;

private:
    struct Candidate {
        float x0, y0, x1, y1;
        float score;
        uint16_t cls;
        uint16_t idx;
    };

    void decode_stub(const void *out, const NP_NPU_TensorInfo &info, Results &res);
    bool decode_st_yolox(const NP_NPU_Output *outs, uint8_t n, Results &res);
    void st_yolox_level(const NP_NPU_Output &o, uint32_t offset, uint8_t lvl, uint16_t &nc, uint32_t &idx);
    template <typename T>
    void st_yolox_level_t(const T *p, const NP_NPU_TensorInfo &info, uint8_t lvl, uint16_t &nc, uint32_t &idx);
    void nms(uint16_t n, Results &res);
    void add_detection(Results &res, uint16_t cls, float score, float x0, float y0, float x1, float y1);

    const Model *_model = nullptr;
    Candidate _cand[NP_OBJECTDETECT_MAX_CANDIDATES];
};
