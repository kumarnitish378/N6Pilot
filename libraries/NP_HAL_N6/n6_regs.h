// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Small register helpers shared by the STM32N6 drivers. Internal to NP_HAL_N6.
 */
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stm32n6xx.h>
#include "board_config.h"

namespace HALN6 {

// Busy-waits until (reg & mask) == value. Returns false after `loops` polls.
// Used before the time base is valid, so it counts loops, not microseconds.
static inline bool wait_bits(const volatile uint32_t &reg, uint32_t mask, uint32_t value,
                             uint32_t loops = 1000000U)
{
    while ((reg & mask) != value) {
        if (loops-- == 0) {
            return false;
        }
    }
    return true;
}

static inline void set_field(volatile uint32_t &reg, uint32_t mask, uint32_t pos, uint32_t value)
{
    reg = (reg & ~mask) | ((value << pos) & mask);
}

enum class GpioSpeed : uint32_t { LOW = 0, MEDIUM = 1, HIGH = 2, VERY_HIGH = 3 };

// Turns on the port clock and sets one pin to an alternate function, push-pull.
void gpio_set_af(GPIO_TypeDef *port, uint32_t pin, uint32_t af, GpioSpeed speed, bool pull_up = false);

// ---- clocks.cpp ----
bool clocks_init();          // PLL1 -> CPU / bus clocks; false: still on HSI
uint32_t cpu_hz();
uint32_t hclk_hz();
uint32_t pclk2_hz();
uint32_t npu_hz();

// ---- memory.cpp ----
bool npu_ram_init();
bool psram_init();           // ends in memory-mapped mode at 0x90000000
const char *psram_error();   // why psram_init() failed
uint8_t psram_read_dcyc_lo();  // read dummy cycles that worked: first and last
uint8_t psram_read_dcyc_hi();

// ---- nor_flash.cpp ----
bool nor_init();             // ends in memory-mapped mode at 0x70000000
const char *nor_error();
uint8_t nor_read_dcyc();

// ---- npu_hw.cpp ----
bool npu_hw_init();          // NPU clocks, reset, bus security, NPU cache

// ---- uart.cpp ----
bool console_uart_init();
void console_uart_write(const uint8_t *buf, size_t len);

} // namespace HALN6
