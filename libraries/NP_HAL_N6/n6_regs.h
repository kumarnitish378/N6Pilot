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

static inline uint32_t MIN_U32(uint32_t a, uint32_t b) { return a < b ? a : b; }
static inline uint32_t MAX_U32(uint32_t a, uint32_t b) { return a > b ? a : b; }

enum class GpioSpeed : uint32_t { LOW = 0, MEDIUM = 1, HIGH = 2, VERY_HIGH = 3 };

// Turns on the port clock and sets one pin to an alternate function, push-pull.
void gpio_set_af(GPIO_TypeDef *port, uint32_t pin, uint32_t af, GpioSpeed speed, bool pull_up = false);

// ---- clocks.cpp ----
bool clocks_init();          // PLL1 -> CPU / bus clocks; false: still on HSI
uint32_t cpu_hz();
uint32_t hclk_hz();
uint32_t pclk1_hz();
uint32_t pclk2_hz();
uint32_t pclk5_hz();
uint32_t npu_hz();
// ICx divider (1..20) from PLL1, at most max_hz; returns the rate, 0 if PLL1 is off
uint32_t ic_clock_enable(uint32_t ic, uint32_t max_hz);

// ---- memory.cpp ----
bool npu_ram_init();
bool psram_init();           // ends in memory-mapped mode at 0x90000000
const char *psram_error();   // why psram_init() failed
uint8_t psram_read_dcyc_lo();  // read dummy cycles that worked: first and last
uint8_t psram_read_dcyc_hi();
uint32_t psram_clock_hz();     // XSPI1 clock in use

// ---- nor_flash.cpp ----
bool nor_init();             // ends in memory-mapped mode at 0x70000000
const char *nor_error();
uint8_t nor_read_dcyc();
uint32_t nor_clock_hz();       // XSPI2 clock in use

// ---- npu_hw.cpp ----
bool npu_hw_init();          // NPU clocks, reset, bus security, NPU cache

// ---- startup.cpp: device interrupts ----
// Every device vector (except the NPU's) goes through one dispatcher; a driver
// attaches its handler at run time. prio: NVIC priority, >= 5 if the handler
// uses FreeRTOS (FreeRTOSConfig.h).
typedef void (*IrqHandler)(void *arg);
void irq_attach(IRQn_Type irq, IrqHandler fn, void *arg, uint32_t prio);

// output pin, push-pull, initial level
void gpio_set_output(GPIO_TypeDef *port, uint32_t pin, bool high);
void gpio_write(GPIO_TypeDef *port, uint32_t pin, bool high);
void gpio_set_input(GPIO_TypeDef *port, uint32_t pin, bool pull_up);
bool gpio_read(GPIO_TypeDef *port, uint32_t pin);

// ---- rif.cpp: resource isolation (the firmware runs secure, CID 1) ----
void rif_master_secure(uint32_t master_index);              // bus master: secure, privileged
void rif_slave_secure(uint32_t reg, uint32_t bit);          // peripheral registers: secure, privileged

void spin_us(uint32_t us);   // busy-wait (xspi.cpp), usable before the time base

// ---- dma.cpp: GPDMA1 channels (secure, privileged) ----
DMA_Channel_TypeDef *dma_alloc(IRQn_Type &irq);    // nullptr if none free
// cache maintenance by address range, whole lines
void dcache_clean(const void *addr, size_t len);
void dcache_invalidate(const void *addr, size_t len);

// ---- uart.cpp ----
bool console_uart_init();
void console_uart_write(const uint8_t *buf, size_t len);

} // namespace HALN6
