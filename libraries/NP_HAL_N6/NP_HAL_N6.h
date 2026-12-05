// SPDX-License-Identifier: GPL-3.0-or-later
/*
  STM32N6 HAL. Register access through CMSIS headers only (modules/CMSIS_6,
  modules/cmsis-device-n6) - no vendor HAL / Cube code.

  Status: core services (startup, caches, time, console over ITM) are written;
  peripheral drivers are TODO and need the board for bring-up:
    clocks/PLL (800 MHz), XSPI PSRAM + NOR, USART console, Ethernet, FDCAN,
    DCMIPP + CSI-2 camera, LTDC display, DMA2D, Neural-ART NPU memory/power.
 */
#pragma once

#include <NP_HAL/NP_HAL.h>

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

namespace HALN6 {

class Console : public NP_HAL::Console {
public:
    void write(const uint8_t *buf, size_t len) override;
};

class Scheduler : public NP_HAL::Scheduler {
public:
    void delay(uint32_t ms) override;
    void delay_microseconds(uint32_t us) override;
};

class Util : public NP_HAL::Util {
public:
    void cache_clean(const void *addr, size_t len) override;
    void cache_invalidate(void *addr, size_t len) override;
    void get_unique_id(uint8_t id[16]) const override;
};

class HAL_N6 : public NP_HAL::HAL {
public:
    HAL_N6();
    void run(int argc, char * const argv[], Callbacks *callbacks) const override;
};

// called from Reset_Handler before C++ constructors
void system_init();

} // namespace HALN6

#endif
