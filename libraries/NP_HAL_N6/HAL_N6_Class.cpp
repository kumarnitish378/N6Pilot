// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "n6_regs.h"
#include "UARTDriver.h"
#include "Network.h"
#include "GFX2D_DMA2D.h"
#include "sdcard.h"
#include <string.h>
#include <FreeRTOS.h>
#include <task.h>

using namespace HALN6;

static Console n6_console;
static Scheduler n6_scheduler;
static Util n6_util;
static GFX2D_DMA2D n6_gfx;
#if HAL_N6_ETH_ENABLED
static Network n6_net;
#define N6_NET &n6_net
#else
#define N6_NET nullptr
#endif
#if HAL_N6_CAN_ENABLED
static CANIface n6_can;
#define N6_CAN &n6_can
#else
#define N6_CAN nullptr
#endif
#if HAL_N6_SDCARD_ENABLED
static SDCard n6_sdcard;
#define N6_SDCARD &n6_sdcard
#else
#define N6_SDCARD nullptr
#endif

HAL_N6::HAL_N6() :
    NP_HAL::HAL(&n6_console, &n6_scheduler, &n6_util,
                N6_NET,
                N6_CAN,
                &n6_gfx,
                N6_SDCARD)
{}

extern "C" uint8_t __ext_ram_start__, __ext_ram_end__;      // linker script
extern "C" uint8_t __npu_ram_start__, __npu_ram_end__;

static void boot_report()
{
    NP_HAL::Console &con = *NP_HAL::get_HAL().console;
    con.printf("\nN6Pilot on %s\n", HAL_BOARD_NAME);
    con.printf("clocks : %s, CPU %lu MHz, HCLK %lu MHz\n",
               boot_status.clocks_ok ? "PLL1" : "FAILED, still on HSI",
               (unsigned long)(cpu_hz() / 1000000U), (unsigned long)(hclk_hz() / 1000000U));
    con.printf("npu ram: %s\n", boot_status.npu_ram_ok ? "ok, 1792 KiB" : "FAILED");
    if (boot_status.psram_ok) {
        con.printf("psram  : ok, 32 MiB, %lu MHz, read dummy cycles %u (%u..%u work)\n",
                   (unsigned long)(psram_clock_hz() / 1000000U), psram_read_dcyc_lo(), psram_read_dcyc_lo(),
                   psram_read_dcyc_hi());
    } else {
        con.printf("psram  : FAILED: %s\n", psram_error());
    }
    if (boot_status.nor_ok) {
        con.printf("flash  : ok, octal DTR, %lu MHz, read dummy cycles %u\n",
                   (unsigned long)(nor_clock_hz() / 1000000U), nor_read_dcyc());
    } else {
        con.printf("flash  : FAILED: %s\n", nor_error());
    }
    con.printf("npu    : %s, %lu MHz\n", boot_status.npu_ok ? "ok" : "FAILED",
               (unsigned long)(npu_hz() / 1000000U));

    // buffers placed in a RAM that did not come up would crash later
    if (!boot_status.npu_ram_ok && &__npu_ram_end__ != &__npu_ram_start__) {
        NP_HAL::panic("this firmware needs the NPU RAM\n");
    }
    if (!boot_status.psram_ok && &__ext_ram_end__ != &__ext_ram_start__) {
        NP_HAL::panic("this firmware needs the PSRAM\n");
    }
}

static void main_thread(void *arg)
{
    NP_HAL::HAL::Callbacks *callbacks = static_cast<NP_HAL::HAL::Callbacks *>(arg);
    n6_gfx.init();
#if HAL_N6_ETH_ENABLED
    n6_net.start();
#endif
    callbacks->setup();
    for (;;) {
        callbacks->loop();
    }
}

void HAL_N6::run(int argc, char * const argv[], Callbacks *callbacks) const
{
    (void)argc;
    (void)argv;
    boot_report();
    n6_console.printf("rtos   : FreeRTOS %s, %lu KiB for thread stacks\n", tskKERNEL_VERSION_NUMBER,
                      (unsigned long)(n6_scheduler.stack_pool_free() / 1024U));
    __enable_irq();         // device interrupts stay masked in the NVIC until a driver enables one
    n6_scheduler.start(main_thread, callbacks);     // setup() and loop() run in the "main" thread
}

NP_HAL::UARTDriver *HAL_N6::serial(uint8_t index) const
{
    return serial_port(index);
}

static const HAL_N6 hal_n6;

const NP_HAL::HAL& NP_HAL::get_HAL()
{
    return hal_n6;
}

// ---- Console: UART (ST-LINK virtual COM port), and ITM port 0 (SWO) when a
// debugger has enabled it ----
void Console::write(const uint8_t *buf, size_t len)
{
    console_uart_write(buf, len);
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
