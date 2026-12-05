// SPDX-License-Identifier: GPL-3.0-or-later
// Model table. Model files are fetched with Tools/scripts/get_assets.py.
#include "NP_ObjectDetect.h"
#include <string.h>

static const char * const person_classes[] = { "person" };
static const char * const bright_classes[] = { "bright" };

static const NP_ObjectDetect::Model models[] = {
    {
        // stand-in for NP_NPU_Stub: no model file, reports the brightest cell
        "stub", "brightest-cell detector (no model)", nullptr,
        224, 224, NP_HAL::PixelFormat::RGB888,
        NP_ObjectDetect::Decoder::STUB, 1, bright_classes,
        0.30f, 0.50f,
        0, {0, 0, 0, 0}, 0.0f, 0.0f, 7,
    },
    {
        /*
          ST Model Zoo object_detection/st_yoloxn, COCO 2017 person, int8.
          Input 256x256x3 uint8 RGB, scale 1/255 inside the model, resized
          with "fit" (stretch) as in training. Output: 3 float heads
          [H, W, 5 + classes] concatenated largest grid first.
          ST reference on STM32N6570-DK: 9.42 ms/inference.
         */
        "st_yoloxn_256", "ST YOLOX-nano person detector 256x256 (ST Model Zoo)",
        "models/st_yoloxn_d033_w025_256/st_yoloxn_d033_w025_256_int8.tflite",
        256, 256, NP_HAL::PixelFormat::RGB888,
        NP_ObjectDetect::Decoder::ST_YOLOX, 1, person_classes,
        0.50f, 0.50f,
        3, {8, 16, 32, 0}, 0.5f, 0.5f, 0,
    },
};

uint32_t NP_ObjectDetect::Model::output_elements() const
{
    if (decoder == Decoder::STUB) {
        return stub_elements;
    }
    uint32_t cells = 0;
    for (uint8_t l = 0; l < nb_levels; l++) {
        cells += uint32_t(in_width / strides[l]) * (in_height / strides[l]);
    }
    return cells * (5U + nb_classes);
}

const NP_ObjectDetect::Model *NP_ObjectDetect::find_model(const char *name)
{
    for (const Model &m : models) {
        if (name != nullptr && strcmp(m.name, name) == 0) {
            return &m;
        }
    }
    return nullptr;
}

const NP_ObjectDetect::Model *NP_ObjectDetect::get_model(uint8_t i)
{
    return i < ARRAY_SIZE(models) ? &models[i] : nullptr;
}

uint8_t NP_ObjectDetect::num_models()
{
    return ARRAY_SIZE(models);
}
