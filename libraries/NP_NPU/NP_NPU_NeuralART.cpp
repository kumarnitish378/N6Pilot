// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_NPU_NeuralART.h"

#if NP_NPU_NEURALART_ENABLED

#include "NP_NPU_NeuralART_glue.h"

extern const NP_HAL::HAL& hal;

// the runtime's NPU interrupt handler signals this (ll_aton_osal_user_impl.h)
static NP_HAL::BinarySemaphore npu_event;

extern "C" void np_na_osal_signal(void)
{
    npu_event.signal_ISR();
}

extern "C" void np_na_osal_wait(void)
{
    npu_event.wait_blocking();
}

static void print_shape(const np_na_buffer &b)
{
    hal.console->printf("  %s: %lu bytes, shape", b.name, (unsigned long)b.len);
    for (uint16_t d = 0; d < b.mem_ndims; d++) {
        hal.console->printf(" %lu", (unsigned long)b.mem_shape[d]);
    }
    hal.console->printf(", scale %f zp %ld\n", double(b.scale), (long)b.zero_point);
}

bool NP_NPU_NeuralART::init()
{
    if (np_na_init() != 0) {
        return false;
    }

    // input: one uint8 / int8 image matching the model table entry
    np_na_buffer in {};
    if (np_na_num_inputs() != 1 || np_na_input(0, &in) != 0) {
        hal.console->printf("NPU: network must have one input\n");
        return false;
    }
    print_shape(in);
    const uint32_t want_in = uint32_t(_io.in_width) * _io.in_height * NP_HAL::bytes_per_pixel(_io.in_format);
    if ((in.dtype != NP_NA_U8 && in.dtype != NP_NA_I8) || in.len != want_in) {
        hal.console->printf("NPU: network input is %lu bytes, the model table says %lu (uint8)\n",
                            (unsigned long)in.len, (unsigned long)want_in);
        return false;
    }
    _input = in.addr;

    // outputs: int8 / uint8 / float, per-tensor quantization, layout {1, H, W, C}
    const int n = np_na_num_outputs();
    if (n < 1 || n > NP_NPU_MAX_OUTPUTS) {
        hal.console->printf("NPU: network has %d outputs (1..%u supported)\n", n, unsigned(NP_NPU_MAX_OUTPUTS));
        return false;
    }
    uint32_t total = 0;
    for (int i = 0; i < n; i++) {
        np_na_buffer b {};
        if (np_na_output(i, &b) != 0) {
            return false;
        }
        print_shape(b);
        NP_NPU_TensorInfo info {NP_NPU_DType::F32, 0, b.scale, b.zero_point};
        switch (b.dtype) {
        case NP_NA_I8:  info.dtype = NP_NPU_DType::I8;  info.elements = b.len;     break;
        case NP_NA_U8:  info.dtype = NP_NPU_DType::U8;  info.elements = b.len;     break;
        case NP_NA_F32: info.dtype = NP_NPU_DType::F32; info.elements = b.len / 4; break;
        default:
            hal.console->printf("NPU: output %d has an unsupported type\n", i);
            return false;
        }
        if (b.per_channel) {
            hal.console->printf("NPU: output %d is quantized per channel (not supported)\n", i);
            return false;
        }
        _outputs[i] = NP_NPU_Output{b.addr, info};
        total += info.elements;
    }
    _num_outputs = uint8_t(n);
    if (total != _io.out_elements) {
        hal.console->printf("NPU: network outputs %lu values, the model table expects %lu\n",
                            (unsigned long)total, (unsigned long)_io.out_elements);
        return false;
    }
    _out_info = _outputs[0].info;
    return true;            // the runtime enabled the NPU interrupt in np_na_init()
}

// runs epochs until one is in flight on the NPU (or all are done)
bool NP_NPU_NeuralART::step_until_waiting()
{
    for (;;) {
        const int r = np_na_step();
        if (r == 2) {
            _done = true;
            return true;
        }
        if (r == 0) {
            return true;        // NPU busy, its interrupt advances the state
        }
    }
}

bool NP_NPU_NeuralART::start(const uint8_t *input)
{
    (void)input;                // the frontend wrote it to input_buffer()
    _done = false;
    return step_until_waiting();
}

bool NP_NPU_NeuralART::wait(uint32_t timeout_ms)
{
    // the thread sleeps while the NPU runs an epoch; other threads get the CPU
    const uint32_t t0 = NP_HAL::millis();
    while (!_done) {
        const uint32_t waited = NP_HAL::millis() - t0;
        if (waited > timeout_ms || !npu_event.wait(timeout_ms - waited)) {
            hal.console->printf("NPU: inference timeout\n");
            np_na_reset();
            return false;
        }
        step_until_waiting();   // a stale signal only costs one extra step
    }
    np_na_reset();

    // the NPU wrote the outputs behind the D-cache
    for (uint8_t i = 0; i < _num_outputs; i++) {
        const NP_NPU_Output &o = _outputs[i];
        const uint32_t bytes = o.info.elements * (o.info.dtype == NP_NPU_DType::F32 ? 4U : 1U);
        hal.util->cache_invalidate(const_cast<void *>(o.data), bytes);
    }
    return true;
}

#endif
