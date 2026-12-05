/*
 * nn_host_ref.c - real model running on the PC, for checking results before
 * the board arrives.
 *
 * TODO: implement once the model is chosen. Two options:
 *   A) Inference server: send the NN input tensor over UDP/TCP to a small Python
 *      script running the quantized .tflite/.onnx, and read the outputs back.
 *   B) Native C: link ST Edge AI Core's generated host/reference code, if the
 *      installed version provides an x86 runtime library for the chosen target.
 * Either way, outputs must be dequantized floats in the layout that
 * pipeline_postprocess() expects for the model.
 */
#include "app_config.h"

#if NN_BACKEND == NN_BACKEND_HOST_REF
#error "TODO: NN_BACKEND_HOST_REF not implemented yet - use NN_BACKEND=NN_BACKEND_STUB"
#endif
