// SPDX-License-Identifier: GPL-3.0-or-later
/*
  STM32N6 HAL. Register access through CMSIS headers only (modules/CMSIS_6,
  modules/cmsis-device-n6) - no vendor HAL / Cube code.

  Status (none of it tested on a board yet):
    written: startup, caches, time, clocks (nominal 600 MHz CPU, overdrive
      800 MHz CPU / 1 GHz NPU), NPU RAM power-up, XSPI1 PSRAM and XSPI2 NOR
      flash (memory-mapped), USART1 console, Neural-ART NPU power/cache
      FreeRTOS, USART2 with GPDMA, FDCAN1, ETH1 RGMII + lwIP
      DCMIPP + CSI-2 camera (IMX335), LTDC display, DMA2D,
      JPEG codec with GPDMA, VENC H.264 (with --enable-venc),
      SDMMC2 microSD card with the internal DMA
 */
#pragma once

#include <NP_HAL/NP_HAL.h>
#if CONFIG_HAL_BOARD == HAL_BOARD_N6
#include "board_config.h"
#endif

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
    bool thread_create(ThreadFn fn, void *arg, const char *name,
                       uint32_t stack_bytes, Priority prio) override;

    // runs main_fn in the "main" thread and starts FreeRTOS; does not return
    void start(void (*main_fn)(void *), void *arg) NP_HAL_NORETURN;
    uint32_t stack_pool_free() const;
};

class Util : public NP_HAL::Util {
public:
    void cache_clean(const void *addr, size_t len) override;
    void cache_invalidate(void *addr, size_t len) override;
    void get_unique_id(uint8_t id[16]) const override;
};

#if HAL_N6_CAN_ENABLED
class CANIface : public NP_HAL::CANIface {
public:
    bool init(uint32_t bitrate) override;
    bool send(const NP_HAL_CANFrame &frame) override;
    bool receive(NP_HAL_CANFrame &frame, uint32_t timeout_us) override;
private:
    static void irq(void *arg);
    static constexpr uint32_t RX_RING = 64;
    bool _open;
    NP_HAL_CANFrame _rx[RX_RING];
    volatile uint32_t _rx_head, _rx_tail;
    uint32_t _rx_overflow;
    NP_HAL::BinarySemaphore _rx_event;
    NP_HAL::Semaphore _tx_sem;
};
#endif

class HAL_N6 : public NP_HAL::HAL {
public:
    HAL_N6();
    void run(int argc, char * const argv[], Callbacks *callbacks) const override;
    NP_HAL::UARTDriver *serial(uint8_t index) const override;
};

// called from Reset_Handler before C++ constructors
void system_init();

// what system_init() managed to bring up
struct BootStatus {
    bool clocks_ok;     // false: CPU still on HSI 64 MHz
    bool console_ok;
    bool npu_ram_ok;
    bool psram_ok;
    bool nor_ok;        // external flash memory-mapped (NPU weights)
    bool npu_ok;        // Neural-ART powered, cache on
};
extern BootStatus boot_status;

} // namespace HALN6

#endif
