// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include <stm32n6xx.h>
#include <stdarg.h>

using namespace HALN6;

// CMSIS convention; updated by the clock setup. Reset value: HSI 64 MHz.
uint32_t SystemCoreClock = 64000000U;

/*
  Time base: the DWT cycle counter extended to 64 bit. Needs no interrupt and
  no peripheral clock. Must be read at least once per 2^32 cycles (5 s at
  800 MHz); the main loop does that.
 */
static uint64_t cycles64()
{
    static uint32_t last;
    static uint32_t high;
    const uint32_t now = DWT->CYCCNT;
    if (now < last) {
        high++;
    }
    last = now;
    return (uint64_t(high) << 32) | now;
}

uint64_t NP_HAL::micros64()
{
    return cycles64() / (SystemCoreClock / 1000000U);
}

uint32_t NP_HAL::micros()
{
    return uint32_t(micros64());
}

uint32_t NP_HAL::millis()
{
    return uint32_t(micros64() / 1000U);
}

void NP_HAL::panic(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    NP_HAL::get_HAL().console->vprintf(fmt, ap);
    va_end(ap);
    __disable_irq();
    for (;;) {
        __BKPT(0);
    }
}

void Scheduler::delay(uint32_t ms)
{
    const uint64_t end = NP_HAL::micros64() + uint64_t(ms) * 1000U;
    while (NP_HAL::micros64() < end) {
        __WFE();    // TODO: sleep until a timer interrupt
    }
}

void Scheduler::delay_microseconds(uint32_t us)
{
    const uint64_t end = NP_HAL::micros64() + us;
    while (NP_HAL::micros64() < end) {
    }
}

extern "C" uint32_t __vectors_start__;    // linker script

void HALN6::system_init()
{
    SCB->VTOR = uint32_t(reinterpret_cast<uintptr_t>(&__vectors_start__));

    // FPU + MVE (Helium) full access: CP10, CP11
    SCB->CPACR |= (3UL << 20) | (3UL << 22);
    __DSB();
    __ISB();

    // cycle counter for the time base
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    SCB_EnableICache();
    SCB_EnableDCache();

    // TODO(board): clocks (PLL -> 800 MHz CPU), RAM power-up for AXISRAM3..6
    // (NPU RAM), XSPI PSRAM memory-mapped mode for .ext_ram
}

#endif
