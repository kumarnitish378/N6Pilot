// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "n6_regs.h"
#include <stdarg.h>
#include <stdio.h>

using namespace HALN6;

// CMSIS convention; updated by the clock setup. Reset value: HSI 64 MHz.
uint32_t SystemCoreClock = 64000000U;

/*
  Time base: the DWT cycle counter extended to 64 bit. Needs no interrupt and
  no peripheral clock. Must be read at least once per 2^32 cycles (5 s at
  800 MHz); the FreeRTOS tick hook does that. Called from any thread or
  interrupt, so the extension runs with interrupts off.
 */
static uint32_t cyc_last;
static uint32_t cyc_high;

static uint64_t cycles64()
{
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    const uint32_t now = DWT->CYCCNT;
    if (now < cyc_last) {
        cyc_high++;
    }
    cyc_last = now;
    const uint64_t r = (uint64_t(cyc_high) << 32) | now;
    __set_PRIMASK(primask);
    return r;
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
    __disable_irq();
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) {
        NP_HAL::get_HAL().console->write(reinterpret_cast<const uint8_t *>(buf),
                                         size_t(n) < sizeof(buf) ? size_t(n) : sizeof(buf) - 1);
    }
    for (;;) {
        __BKPT(0);
    }
}

extern "C" uint32_t __vectors_start__;    // linker script
extern "C" uint8_t __nocache_start__[], __nocache_end__[];
extern "C" uint8_t __ext_nocache_start__[], __ext_nocache_end__[];

/*
  MPU: everything keeps the default memory map (PRIVDEFENA) except the
  non-cacheable regions (normal memory, no caching):
    0: .nocache in AXISRAM (DMA descriptors, small DMA buffers)
    1: .ext_nocache in PSRAM (video encoder reference frames and streams)
 */
static void mpu_region(uint32_t n, const uint8_t *start_p, const uint8_t *end_p)
{
    const uint32_t start = uint32_t(reinterpret_cast<uintptr_t>(start_p));
    const uint32_t end = uint32_t(reinterpret_cast<uintptr_t>(end_p));
    if (end == start) {
        return;
    }
    MPU->RNR = n;
    MPU->RBAR = (start & MPU_RBAR_BASE_Msk) |
                (1U << MPU_RBAR_AP_Pos) |   // read/write, any privilege
                MPU_RBAR_XN_Msk;
    MPU->RLAR = ((end - 1U) & MPU_RLAR_LIMIT_Msk) |
                (0U << MPU_RLAR_AttrIndx_Pos) | MPU_RLAR_EN_Msk;
}

static void mpu_init()
{
    ARM_MPU_Disable();
    MPU->MAIR0 = 0x44U;                     // attribute 0: normal, inner/outer non-cacheable
    mpu_region(0, __nocache_start__, __nocache_end__);
    mpu_region(1, __ext_nocache_start__, __ext_nocache_end__);
    ARM_MPU_Enable(MPU_CTRL_PRIVDEFENA_Msk);
}

BootStatus HALN6::boot_status;

/*
  Runs from Reset_Handler after .data/.bss and before C++ constructors, so it
  may only use plain data. Order matters:
    clocks first (UART baud and XSPI clock depend on them), then the RAMs the
    application's buffers live in, then caches last so the PSRAM test reaches
    the device.
  Results go to boot_status; HAL_N6::run() reports them on the console.
 */
void HALN6::system_init()
{
    SCB->VTOR = uint32_t(reinterpret_cast<uintptr_t>(&__vectors_start__));

    // FPU + MVE (Helium) full access: CP10, CP11
    SCB->CPACR |= (3UL << 20) | (3UL << 22);
    __DSB();
    __ISB();

    boot_status.clocks_ok = clocks_init();

    // cycle counter for the time base, restarted at the final CPU clock
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    boot_status.console_ok = console_uart_init();
    boot_status.npu_ram_ok = npu_ram_init();
    boot_status.psram_ok = psram_init();
    boot_status.nor_ok = nor_init();
    boot_status.npu_ok = npu_hw_init();

    mpu_init();
    SCB_EnableICache();
    SCB_EnableDCache();
}

#endif
