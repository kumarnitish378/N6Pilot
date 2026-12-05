// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_ObjectDetect.h"

#include <NP_Math/NP_Math.h>
#include <algorithm>
#include <math.h>

const char *NP_ObjectDetect::class_name(uint16_t cls) const
{
    return (_model != nullptr && cls < _model->nb_classes) ? _model->class_names[cls] : "?";
}

uint16_t NP_ObjectDetect::decode(const NP_NPU_Output *outs, uint8_t n, uint32_t frame_id,
                                 uint16_t src_width, uint16_t src_height, Results &res)
{
    res.frame_id = frame_id;
    res.src_width = src_width;
    res.src_height = src_height;
    res.count = 0;
    if (_model == nullptr || outs == nullptr || n == 0 || outs[0].data == nullptr) {
        return 0;
    }
    switch (_model->decoder) {
    case Decoder::STUB:
        if (outs[0].info.elements >= _model->output_elements()) {
            decode_stub(outs[0].data, outs[0].info, res);
        }
        break;
    case Decoder::ST_YOLOX:
        decode_st_yolox(outs, n, res);
        break;
    }
    return res.count;
}

// normalized corner box -> detection in source pixels
void NP_ObjectDetect::add_detection(Results &res, uint16_t cls, float score,
                                    float x0, float y0, float x1, float y1)
{
    if (res.count >= NP_OBJECTDETECT_MAX_DETECTIONS) {
        return;
    }
    x0 = constrain_float(x0, 0.0f, 1.0f);
    y0 = constrain_float(y0, 0.0f, 1.0f);
    x1 = constrain_float(x1, 0.0f, 1.0f);
    y1 = constrain_float(y1, 0.0f, 1.0f);
    Detection &d = res.det[res.count++];
    d.cls = cls;
    d.score = score;
    d.x = x0 * res.src_width;
    d.y = y0 * res.src_height;
    d.w = (x1 - x0) * res.src_width;
    d.h = (y1 - y0) * res.src_height;
}

void NP_ObjectDetect::decode_stub(const void *out, const NP_NPU_TensorInfo &info, Results &res)
{
    uint32_t n = uint32_t(info.dequant(out, 0));
    n = MIN(n, (info.elements - 1) / 6);
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t b = 1 + i * 6;
        const float score = info.dequant(out, b + 1);
        if (score < _model->conf_threshold) {
            continue;
        }
        const float cx = info.dequant(out, b + 2), cy = info.dequant(out, b + 3);
        const float w = info.dequant(out, b + 4), h = info.dequant(out, b + 5);
        add_detection(res, uint16_t(info.dequant(out, b)), score,
                      cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f);
    }
}

/*
  ST YOLOX, matching the ST Model Zoo decode:
    per level, per cell [tx, ty, tw, th, obj, cls...] (raw logits)
    cx = (col + sigmoid(tx)) / W        cy = (row + sigmoid(ty)) / H
    w  = anchor_w * exp(tw)             h  = anchor_h * exp(th)
    score = sigmoid(obj) * softmax(cls) (= sigmoid(obj) for one class)
  then class-wise greedy NMS.

  For one class the objectness test is done on the raw value - for int8
  outputs in the quantized domain - so the ~99% of cells that are background
  cost one compare each and are never dequantized.
 */
bool NP_ObjectDetect::decode_st_yolox(const NP_NPU_Output *outs, uint8_t n, Results &res)
{
    const Model &m = *_model;
    const uint32_t attrs = 5U + m.nb_classes;
    uint16_t nc = 0;
    uint32_t idx = 0;

    if (n == 1) {
        // all heads in one tensor, largest grid first
        if (outs[0].info.elements < m.output_elements()) {
            return false;
        }
        uint32_t offset = 0;
        for (uint8_t lvl = 0; lvl < m.nb_levels; lvl++) {
            st_yolox_level(outs[0], offset, lvl, nc, idx);
            offset += uint32_t(m.in_width / m.strides[lvl]) * (m.in_height / m.strides[lvl]) * attrs;
        }
    } else {
        // one tensor per head: match heads by size, decode largest grid first
        // so the candidate order (NMS tie-break) is the same as above
        for (uint8_t lvl = 0; lvl < m.nb_levels; lvl++) {
            const uint32_t want = uint32_t(m.in_width / m.strides[lvl]) * (m.in_height / m.strides[lvl]) * attrs;
            const NP_NPU_Output *o = nullptr;
            for (uint8_t i = 0; i < n; i++) {
                if (outs[i].data != nullptr && outs[i].info.elements == want) {
                    o = &outs[i];
                }
            }
            if (o == nullptr) {
                return false;
            }
            st_yolox_level(*o, 0, lvl, nc, idx);
        }
    }
    nms(nc, res);
    return true;
}

void NP_ObjectDetect::st_yolox_level(const NP_NPU_Output &o, uint32_t offset, uint8_t lvl, uint16_t &nc, uint32_t &idx)
{
    switch (o.info.dtype) {
    case NP_NPU_DType::F32:
        st_yolox_level_t(static_cast<const float *>(o.data) + offset, o.info, lvl, nc, idx);
        break;
    case NP_NPU_DType::I8:
        st_yolox_level_t(static_cast<const int8_t *>(o.data) + offset, o.info, lvl, nc, idx);
        break;
    case NP_NPU_DType::U8:
        st_yolox_level_t(static_cast<const uint8_t *>(o.data) + offset, o.info, lvl, nc, idx);
        break;
    }
}

template <typename T>
void NP_ObjectDetect::st_yolox_level_t(const T *p, const NP_NPU_TensorInfo &info, uint8_t lvl,
                                       uint16_t &nc, uint32_t &idx)
{
    const Model &m = *_model;
    const uint32_t attrs = 5U + m.nb_classes;
    const float conf_th = m.conf_threshold;
    const bool quantized = info.dtype != NP_NPU_DType::F32;

    // sigmoid(x) >= th  <=>  x >= logit(th); in raw units q >= logit/scale + zp
    float raw_obj_th = logitf_np(conf_th);
    if (quantized) {
        raw_obj_th = raw_obj_th / info.scale + float(info.zero_point);
    }
    auto deq = [&](const T *q, uint32_t a) -> float {
        return quantized ? info.scale * (float(q[a]) - float(info.zero_point)) : float(q[a]);
    };

    const uint16_t gw = m.in_width / m.strides[lvl];
    const uint16_t gh = m.in_height / m.strides[lvl];
    const float inv_gw = 1.0f / gw, inv_gh = 1.0f / gh;
    for (uint16_t row = 0; row < gh; row++) {
        for (uint16_t col = 0; col < gw; col++, p += attrs, idx++) {
            uint16_t cls = 0;
            float score;
            if (m.nb_classes == 1) {
                if (float(p[4]) < raw_obj_th) {
                    continue;                   // fast reject, no exp()
                }
                score = sigmoidf_np(deq(p, 4));
            } else {
                float mx = deq(p, 5);
                for (uint16_t c = 1; c < m.nb_classes; c++) {
                    const float v = deq(p, 5U + c);
                    if (v > mx) {
                        mx = v;
                        cls = c;
                    }
                }
                float sum = 0;
                for (uint16_t c = 0; c < m.nb_classes; c++) {
                    sum += expf(deq(p, 5U + c) - mx);
                }
                score = sigmoidf_np(deq(p, 4)) / sum;
            }
            if (score < conf_th || nc >= NP_OBJECTDETECT_MAX_CANDIDATES) {
                continue;
            }
            const float cx = (col + sigmoidf_np(deq(p, 0))) * inv_gw;
            const float cy = (row + sigmoidf_np(deq(p, 1))) * inv_gh;
            const float hw = 0.5f * m.anchor_w * expf(deq(p, 2));
            const float hh = 0.5f * m.anchor_h * expf(deq(p, 3));
            Candidate &c = _cand[nc++];
            c.x0 = cx - hw;
            c.y0 = cy - hh;
            c.x1 = cx + hw;
            c.y1 = cy + hh;
            c.score = score;
            c.cls = cls;
            c.idx = uint16_t(idx);
        }
    }
}

static float iou(float ax0, float ay0, float ax1, float ay1, float bx0, float by0, float bx1, float by1)
{
    const float ix = MIN(ax1, bx1) - MAX(ax0, bx0);
    const float iy = MIN(ay1, by1) - MAX(ay0, by0);
    if (ix <= 0 || iy <= 0) {
        return 0;
    }
    const float inter = ix * iy;
    const float uni = (ax1 - ax0) * (ay1 - ay0) + (bx1 - bx0) * (by1 - by0) - inter;
    return uni > 0 ? inter / uni : 0;
}

void NP_ObjectDetect::nms(uint16_t n, Results &res)
{
    // highest score first; equal scores keep scan order, as the Python reference
    std::sort(_cand, _cand + n, [](const Candidate &a, const Candidate &b) {
        return a.score != b.score ? a.score > b.score : a.idx < b.idx;
    });
    for (uint16_t i = 0; i < n; i++) {
        const Candidate &a = _cand[i];
        if (a.score <= 0) {
            continue;                               // suppressed
        }
        add_detection(res, a.cls, a.score, a.x0, a.y0, a.x1, a.y1);
        for (uint16_t j = i + 1; j < n; j++) {
            Candidate &b = _cand[j];
            if (b.cls == a.cls && b.score > 0 &&
                iou(a.x0, a.y0, a.x1, a.y1, b.x0, b.y0, b.x1, b.y1) > _model->iou_threshold) {
                b.score = 0;
            }
        }
    }
}

static inline void put16(uint8_t *p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }

static uint16_t to_u16(float v)
{
    return uint16_t(constrain_float(v + 0.5f, 0.0f, 65535.0f));
}

size_t NP_ObjectDetect::Results::encode(uint8_t *buf, size_t cap) const
{
    const size_t need = 12U + size_t(count) * 12U;
    if (cap < need) {
        return 0;
    }
    static constexpr uint32_t MAGIC = 0x5352364E;   // "N6RS"
    put16(buf + 0, uint16_t(MAGIC));
    put16(buf + 2, uint16_t(MAGIC >> 16));
    put16(buf + 4, uint16_t(frame_id));
    put16(buf + 6, uint16_t(frame_id >> 16));
    put16(buf + 8, count);
    put16(buf + 10, 0);
    for (uint16_t i = 0; i < count; i++) {
        const Detection &d = det[i];
        uint8_t *p = buf + 12 + size_t(i) * 12;
        put16(p + 0, d.cls);
        put16(p + 2, to_u16(d.score * 1000.0f));
        put16(p + 4, to_u16(d.x));
        put16(p + 6, to_u16(d.y));
        put16(p + 8, to_u16(d.w));
        put16(p + 10, to_u16(d.h));
    }
    return need;
}
