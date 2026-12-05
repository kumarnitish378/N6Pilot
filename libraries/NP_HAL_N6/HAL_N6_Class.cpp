// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include <stm32n6xx.h>
#include <string.h>

using namespace HALN6;

static Console n6_console;
static Scheduler n6_scheduler;
static Util n6_util;
static NP_HAL::GFX2D_Software n6_gfx;     // TODO: DMA2D backend

HAL_N6::HAL_N6() :
    NP_HAL::HAL(&n6_console, &n6_scheduler, &n6_util,
                nullptr,        // network: TODO Ethernet + lwIP
                nullptr,        // CAN: TODO FDCAN
                &n6_gfx)
{}

void HAL_N6::run(int argc, char * const argv[], Callbacks *callbacks) const
{
    (void)argc;
    (void)argv;
    callbacks->setup();
    for (;;) {
        callbacks->loop();
    }
}

static const HAL_N6 hal_n6;

const NP_HAL::HAL& NP_HAL::get_HAL()
{
    return hal_n6;
}

// ---- Console: ITM stimulus port 0 (SWO), works with any debugger ----
// TODO: USART1 on the ST-LINK virtual COM port once clocks/GPIO are up
void Console::write(const uint8_t *buf, size_t len)
{
    if ((ITM->TCR & ITM_TCR_ITMENA_Msk) == 0 || (ITM->TER & 1U) == 0) {
        return;     // no debugger listening
    }
    for (size_t i = 0; i < len; i++) {
        ITM_SendChar(buf[i]);
    }
}

// ---- Util: D-cache maintenance for DMA / NPU buffers ----
void Util::cache_clean(const void *addr, size_t len)
{
    SCB_CleanDCache_by_Addr(const_cast<void *>(addr), int32_t(len));
}

void Util::cache_invalidate(void *addr, size_t len)
{
    SCB_InvalidateDCache_by_Addr(addr, int32_t(len));
}

void Util::get_unique_id(uint8_t id[16]) const
{
    memset(id, 0, 16);
    // TODO: read the 96-bit device UID once its address is confirmed for STM32N6
}

#endif
