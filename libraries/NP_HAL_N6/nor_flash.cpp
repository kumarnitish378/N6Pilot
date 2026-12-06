// SPDX-License-Identifier: GPL-3.0-or-later
/*
  External NOR flash: Macronix MX66UW1G45G (128 MiB) on XSPI2 port 2,
  switched to octal DTR and memory-mapped at 0x70000000 (read only). The NPU
  reads the network weights from here.

    1. VDDIO3 valid at 1.8 V, pins to XSPI2, controller at 50 MHz
    2. reset in both protocols (the flash may still be in octal mode after
       a warm reset), then read 32 reference bytes in plain SPI
    3. CR2: 20 dummy cycles, then octal DTR (DOPI)
    4. memory-mapped octal DTR read (0xEE11) at HAL_N6_NOR_PRESCALER, and
       compare with the reference bytes

  Programming the flash is done from the PC (STM32CubeProgrammer + external
  loader, see Tools/scripts/uploader_n6.py), not here.

  UNTESTED on hardware. Settings are in board_config.h.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "xspi.h"

namespace HALN6 {

#if HAL_N6_NOR_ENABLED

static constexpr uint32_t NOR_BASE = 0x70000000U;

static const char *_nor_error;
static uint8_t _nor_dcyc;
static uint32_t _nor_clock_hz;

const char *nor_error() { return _nor_error; }
uint8_t nor_read_dcyc() { return _nor_dcyc; }
uint32_t nor_clock_hz() { return _nor_clock_hz; }

static bool fail(const char *why)
{
    _nor_error = why;
    return false;
}

// 1-line SPI command, optional 32-bit address and 1-line data
static constexpr XspiCmd spi(uint8_t instr, bool addr, bool data)
{
    return XspiCmd{instr, XspiCmd::L1, false, 0,
                   addr ? XspiCmd::L1 : XspiCmd::NONE, false, 3,
                   data ? XspiCmd::L1 : XspiCmd::NONE, false, false, 0};
}

// octal DTR command: 16-bit instruction (code, inverted code)
static constexpr XspiCmd opi(uint16_t instr, bool addr, bool data, bool dqs, uint8_t dummy)
{
    return XspiCmd{instr, XspiCmd::L8, true, 1,
                   addr ? XspiCmd::L8 : XspiCmd::NONE, true, 3,
                   data ? XspiCmd::L8 : XspiCmd::NONE, true, dqs, dummy};
}

static bool wait_not_busy_spi()
{
    for (uint32_t i = 0; i < 100000U; i++) {
        uint8_t sr;
        if (!xspi_read(XSPI2, spi(0x05, false, true), 0, &sr, 1)) {
            return false;
        }
        if ((sr & 0x01U) == 0) {        // WIP
            return true;
        }
    }
    return false;
}

static bool write_cr2_spi(uint32_t addr, uint8_t value)
{
    return xspi_write(XSPI2, spi(0x06, false, false), 0, nullptr, 0) &&      // write enable
           xspi_write(XSPI2, spi(0x72, true, true), addr, &value, 1) &&       // write CR2
           wait_not_busy_spi();
}

static void pins_init()
{
    const uint32_t pins[] = { 0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11 };
    for (uint32_t p : pins) {
        // pull-ups on DQS (PN0) and NCS (PN1), as ST's BSP
        gpio_set_af(GPION, p, HAL_N6_NOR_AF, GpioSpeed::VERY_HIGH, p <= 1U);
    }
}

static bool matches(const uint8_t *ref, uint32_t len)
{
    const volatile uint8_t *mm = reinterpret_cast<const volatile uint8_t *>(NOR_BASE + HAL_N6_NOR_WEIGHTS_OFFSET);
    for (uint32_t i = 0; i < len; i++) {
        if (mm[i] != ref[i]) {
            return false;
        }
    }
    return true;
}

bool nor_init()
{
    // port N is supplied by VDDIO3, 1.8 V on the board
    PWR->SVMCR3 |= PWR_SVMCR3_VDDIO3VRSEL_Msk;
    PWR->SVMCR3 |= PWR_SVMCR3_VDDIO3SV_Msk;

    RCC->AHB5ENSR = RCC_AHB5ENSR_XSPI2ENS_Msk | RCC_AHB5ENSR_XSPIMENS_Msk;
    (void)RCC->AHB5ENR;
    set_field(RCC->CCIPR6, RCC_CCIPR6_XSPI2SEL_Msk, RCC_CCIPR6_XSPI2SEL_Pos, 0U);   // HCLK
    RCC->AHB5RSTSR = RCC_AHB5RSTSR_XSPI2RSTS_Msk;          // the boot ROM may have used it
    (void)RCC->AHB5RSTR;
    RCC->AHB5RSTCR = RCC_AHB5RSTCR_XSPI2RSTC_Msk;
    XSPIM->CR = 0;          // direct mode
    pins_init();

    xspi_setup(XSPI2,
               (1U << XSPI_DCR1_MTYP_Pos) |                                   // Macronix
               ((HAL_N6_NOR_SIZE_LOG2 - 1U) << XSPI_DCR1_DEVSIZE_Pos) |
               (7U << XSPI_DCR1_CSHT_Pos),                                    // CS high 8 cycles (ST)
               3U,                                                            // 50 MHz for setup
               0U, 0U, true);

    // reset from octal DTR, then from SPI
    xspi_write(XSPI2, opi(0x6699, false, false, false, 0), 0, nullptr, 0);
    xspi_write(XSPI2, opi(0x9966, false, false, false, 0), 0, nullptr, 0);
    spin_us(100);
    if (!xspi_write(XSPI2, spi(0x66, false, false), 0, nullptr, 0) ||
        !xspi_write(XSPI2, spi(0x99, false, false), 0, nullptr, 0)) {
        return fail("reset command timeout");
    }
    spin_us(50000);

    uint8_t ref[32];
    if (!xspi_read(XSPI2, spi(0x13, true, true), HAL_N6_NOR_WEIGHTS_OFFSET, ref, sizeof(ref))) {
        return fail("SPI read timeout");
    }

    if (!write_cr2_spi(0x00000300U, 0x00U) ||       // 20 dummy cycles
        !write_cr2_spi(0x00000000U, 0x02U)) {       // DTR octal (DOPI)
        return fail("CR2 write failed");
    }
    spin_us(1000);

    // 50 MHz unless the VDDIO3 high-speed I/O fuse is set
    const uint32_t presc = xspi_prescaler_for_io(HAL_N6_NOR_PRESCALER, OTP_HSLV_VDDIO3);
    _nor_clock_hz = hclk_hz() / (presc + 1U);
    xspi_set_prescaler(XSPI2, presc);

    // the configured dummy count first, then ST's application value
    const uint8_t tries[] = { uint8_t(HAL_N6_NOR_READ_DCYC), 10U };
    for (uint8_t d : tries) {
        if (!xspi_memory_mapped(XSPI2, opi(0xEE11, true, true, true, d), nullptr)) {
            return fail("memory-mapped mode");
        }
        if (matches(ref, sizeof(ref))) {
            _nor_dcyc = d;
            return true;
        }
        if (!xspi_abort(XSPI2)) {
            return fail("abort timeout");
        }
    }
    return fail("octal reads differ from SPI reads");
}

#else
bool nor_init() { return false; }
const char *nor_error() { return "disabled"; }
uint32_t nor_clock_hz() { return 0; }
uint8_t nor_read_dcyc() { return 0; }
#endif

} // namespace HALN6

#endif
