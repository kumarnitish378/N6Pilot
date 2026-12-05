// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_NPU_NeuralART.h"

#if NP_NPU_NEURALART_ENABLED

extern const NP_HAL::HAL& hal;

bool NP_NPU_NeuralART::init()
{
    // TODO: power/clock the NPU and its RAMs, load the generated network
    hal.console->printf("NPU: Neural-ART backend not implemented yet\n");
    return false;
}

bool NP_NPU_NeuralART::start(const uint8_t *input)
{
    (void)input;
    return false;
}

bool NP_NPU_NeuralART::wait(uint32_t timeout_ms)
{
    (void)timeout_ms;
    return false;
}

#endif
