// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Glue to ST's Neural-ART runtime (ll_aton) and the generated network
  ("network": the name ST Edge AI Core gives it by default). C, because the
  runtime's declaration macro uses C designated initializers.

  The runtime and the generated network are not part of N6Pilot (ST license);
  the build finds them with --npu-runtime / --npu-model, see NP_NPU_NeuralART.h.
 */
#if defined(NP_NPU_NEURALART_ENABLED) && NP_NPU_NEURALART_ENABLED

#include "NP_NPU_NeuralART_glue.h"

#include "ll_aton_runtime.h"

LL_ATON_DECLARE_NAMED_NN_INSTANCE_AND_INTERFACE(network);

static int count(const LL_Buffer_InfoTypeDef *b)
{
    int n = 0;
    while (b != NULL && b[n].name != NULL) {
        n++;
    }
    return n;
}

static enum np_na_dtype dtype(const LL_Buffer_InfoTypeDef *b)
{
    switch (b->type) {
    case DataType_UINT8: return NP_NA_U8;
    case DataType_INT8:  return NP_NA_I8;
    case DataType_FLOAT: return NP_NA_F32;
    default:             return NP_NA_OTHER;
    }
}

static int fill(const LL_Buffer_InfoTypeDef *list, int i, struct np_na_buffer *out)
{
    if (i < 0 || i >= count(list)) {
        return -1;
    }
    const LL_Buffer_InfoTypeDef *b = &list[i];
    out->name = b->name;
    out->addr = LL_Buffer_addr_start(b);
    out->len = LL_Buffer_len(b);
    out->dtype = dtype(b);
    out->scale = (b->scale != NULL) ? b->scale[0] : 1.0f;
    out->zero_point = (b->offset != NULL) ? b->offset[0] : 0;
    out->per_channel = b->per_channel;
    out->mem_ndims = b->mem_ndims;
    out->mem_shape = b->mem_shape;
    return 0;
}

int np_na_init(void)
{
    LL_ATON_RT_RuntimeInit();
    LL_ATON_RT_Init_Network(&NN_Instance_network);
    return 0;
}

int np_na_num_inputs(void)
{
    return count(LL_ATON_Input_Buffers_Info(&NN_Instance_network));
}

int np_na_num_outputs(void)
{
    return count(LL_ATON_Output_Buffers_Info(&NN_Instance_network));
}

int np_na_input(int i, struct np_na_buffer *b)
{
    return fill(LL_ATON_Input_Buffers_Info(&NN_Instance_network), i, b);
}

int np_na_output(int i, struct np_na_buffer *b)
{
    return fill(LL_ATON_Output_Buffers_Info(&NN_Instance_network), i, b);
}

int np_na_step(void)
{
    switch (LL_ATON_RT_RunEpochBlock(&NN_Instance_network)) {
    case LL_ATON_RT_DONE:   return 2;
    case LL_ATON_RT_NO_WFE: return 1;
    default:                return 0;
    }
}

void np_na_reset(void)
{
    LL_ATON_RT_Reset_Network(&NN_Instance_network);
}

#endif
