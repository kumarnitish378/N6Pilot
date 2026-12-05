// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_NPU.h"
#include "NP_NPU_Backend.h"
#include "NP_NPU_NeuralART.h"
#include "NP_NPU_SITL.h"
#include "NP_NPU_Stub.h"

#include <new>
#include <string.h>

extern const NP_HAL::HAL& hal;

NP_NPU *NP_NPU::_singleton;

// Input tensor for backends without a fixed input address, cache-line aligned
// so clean/invalidate never touches neighbouring data. In NPU SRAM, unless the
// Neural-ART backend is built: its network owns the NPU SRAM.
#if NP_NPU_NEURALART_ENABLED
#define NP_NPU_INPUT_SECTION HAL_EXT_RAM_SECTION
#else
#define NP_NPU_INPUT_SECTION HAL_NPU_RAM_SECTION
#endif
static uint8_t npu_input[NP_CACHE_ALIGN_UP(NP_NPU_MAX_INPUT_BYTES)] NP_NPU_INPUT_SECTION NP_ALIGNED(HAL_CACHE_LINE_SIZE);

uint8_t *NP_NPU_Backend::input_buffer()
{
    return npu_input;
}

NP_NPU::NP_NPU()
{
    _singleton = this;
}

NP_NPU::Type NP_NPU::type_from_name(const char *name)
{
    if (name == nullptr) {
        return Type::NONE;
    }
    if (strcmp(name, "stub") == 0) {
        return Type::STUB;
    }
    if (strcmp(name, "sitl") == 0) {
        return Type::SITL;
    }
    if (strcmp(name, "neuralart") == 0) {
        return Type::NEURALART;
    }
    return Type::NONE;
}

NP_NPU::Type NP_NPU::default_type()
{
#if NP_NPU_NEURALART_ENABLED
    return Type::NEURALART;
#elif NP_NPU_SITL_ENABLED
    return Type::SITL;
#elif NP_NPU_STUB_ENABLED
    return Type::STUB;
#else
    return Type::NONE;
#endif
}

bool NP_NPU::init(Type type, const ModelIO &io)
{
    if (_backend != nullptr) {
        return false;
    }
    if (uint32_t(io.in_width) * io.in_height * NP_HAL::bytes_per_pixel(io.in_format) > NP_NPU_MAX_INPUT_BYTES ||
        io.out_elements > NP_NPU_MAX_OUTPUT_ELEMS) {
        hal.console->printf("NPU: model too large for this build\n");
        return false;
    }

    /*
      Backends are constructed once into static storage: no heap use, and only
      the backends compiled in take memory.
     */
    switch (type) {
#if NP_NPU_STUB_ENABLED
    case Type::STUB: {
        alignas(NP_NPU_Stub) static uint8_t mem[sizeof(NP_NPU_Stub)];
        _backend = new (mem) NP_NPU_Stub(io);
        break;
    }
#endif
#if NP_NPU_SITL_ENABLED
    case Type::SITL: {
        alignas(NP_NPU_SITL) static uint8_t mem[sizeof(NP_NPU_SITL)];
        _backend = new (mem) NP_NPU_SITL(io);
        break;
    }
#endif
#if NP_NPU_NEURALART_ENABLED
    case Type::NEURALART: {
        alignas(NP_NPU_NeuralART) static uint8_t mem[sizeof(NP_NPU_NeuralART)];
        _backend = new (mem) NP_NPU_NeuralART(io);
        break;
    }
#endif
    default:
        hal.console->printf("NPU: backend %u not in this build\n", unsigned(type));
        return false;
    }

    if (!_backend->init()) {
        hal.console->printf("NPU: %s init failed\n", _backend->name());
        _backend = nullptr;
        return false;
    }
    _input = NP_HAL::ImageView::make(_backend->input_buffer(), io.in_width, io.in_height, io.in_format);
    return true;
}

bool NP_NPU::start()
{
    if (_backend == nullptr || _busy) {
        return false;
    }
    // the NPU reads the input from memory: write back what the CPU / DMA2D cached
    hal.util->cache_clean(_input.data, _input.size_bytes());
    _start_us = NP_HAL::micros();
    _busy = _backend->start(_input.data);
    return _busy;
}

bool NP_NPU::wait(uint32_t timeout_ms)
{
    if (_backend == nullptr || !_busy) {
        return false;
    }
    if (!_backend->wait(timeout_ms)) {
        _busy = false;
        return false;
    }
    _busy = false;
    _last_us = NP_HAL::micros() - _start_us;
    return true;
}

uint8_t NP_NPU::num_outputs() const
{
    return _backend ? _backend->num_outputs() : 0;
}

NP_NPU_Output NP_NPU::output(uint8_t i) const
{
    if (_backend == nullptr || i >= _backend->num_outputs()) {
        return NP_NPU_Output{nullptr, {NP_NPU_DType::F32, 0, 1.0f, 0}};
    }
    return _backend->output_at(i);
}

const char *NP_NPU::name() const
{
    return _backend ? _backend->name() : "none";
}
