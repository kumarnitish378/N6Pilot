// SPDX-License-Identifier: GPL-3.0-or-later
/*
  On-chip NPU RAM and external PSRAM.

  NPU RAM: AXISRAM3..6 (4 x 448 KiB at 0x34200000) are off after reset. They
  get their clock, are taken out of shutdown in RAMCFG and are spot-checked.

  PSRAM: AP Memory APS256XX (32 MiB, x16, 1.8 V) on XSPI1 port 1. Octal
  instructions, DTR address, 16-line DTR data with DQS. Steps:
    1. VDDIO2 supply valid at 1.8 V, pins to XSPI1, XSPIM direct mode
    2. global reset, mode registers (latency 7, x16 mode)
    3. read dummy cycles: write a pattern, read it back with each value in
       HAL_N6_PSRAM_READ_DCYC_MIN..MAX (expected: 6)
    4. memory-mapped mode at 0x90000000, data, byte-mask and address tests
  Runs before the D-cache is on, so the test reaches the device.

  UNTESTED on hardware. Settings are in board_config.h.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "xspi.h"

namespace HALN6 {

// ------------------------------------------------------------------ NPU RAM

bool npu_ram_init()
{
#if HAL_N6_NPU_RAM_ENABLED
    RCC->MEMENSR = RCC_MEMENSR_AXISRAM3ENS_Msk | RCC_MEMENSR_AXISRAM4ENS_Msk |
                   RCC_MEMENSR_AXISRAM5ENS_Msk | RCC_MEMENSR_AXISRAM6ENS_Msk;
    RCC->AHB2ENSR = RCC_AHB2ENSR_RAMCFGENS_Msk;
    (void)RCC->AHB2ENR;

    RAMCFG_TypeDef * const banks[] = {
        RAMCFG_SRAM3_AXI, RAMCFG_SRAM4_AXI, RAMCFG_SRAM5_AXI, RAMCFG_SRAM6_AXI
    };
    for (RAMCFG_TypeDef *b : banks) {
        b->CR &= ~RAMCFG_CR_SRAMSD_Msk;
    }
    __DSB();

    // first and last word of each bank
    constexpr uint32_t base = 0x34200000U;
    constexpr uint32_t bank_size = 448U * 1024U;
    for (uint32_t i = 0; i < 4; i++) {
        volatile uint32_t *first = reinterpret_cast<volatile uint32_t *>(base + i * bank_size);
        volatile uint32_t *last = reinterpret_cast<volatile uint32_t *>(base + (i + 1) * bank_size - 4U);
        *first = 0xA5A50000U | i;
        *last = 0x5A5A0000U | i;
        if (*first != (0xA5A50000U | i) || *last != (0x5A5A0000U | i)) {
            return false;
        }
    }
    return true;
#else
    return false;
#endif
}

// ------------------------------------------------------------------ PSRAM

#if HAL_N6_PSRAM_ENABLED

static constexpr uint32_t PSRAM_BASE = 0x90000000U;

// APS256XX: 8-line SDR instruction, 8-line DTR 32-bit address
static constexpr XspiCmd cmd(uint8_t instr, XspiCmd::Lines data_lines, bool dqs, uint8_t dummy)
{
    return XspiCmd{instr, XspiCmd::L8, false, 0, XspiCmd::L8, true, 3, data_lines, true, dqs, dummy};
}
static constexpr uint8_t CMD_READ = 0x20;       // linear burst read
static constexpr uint8_t CMD_WRITE = 0xA0;      // linear burst write
static constexpr uint8_t CMD_MR_WRITE = 0xC0;
static constexpr uint8_t CMD_RESET = 0xFF;

static const char *_psram_error;
static uint8_t _dcyc_lo, _dcyc_hi;
static uint32_t _clock_hz;

const char *psram_error() { return _psram_error; }
uint8_t psram_read_dcyc_lo() { return _dcyc_lo; }
uint8_t psram_read_dcyc_hi() { return _dcyc_hi; }
uint32_t psram_clock_hz() { return _clock_hz; }

static bool fail(const char *why)
{
    _psram_error = why;
    return false;
}

static bool mr_write(uint8_t reg, uint8_t value)
{
    const uint8_t two[2] = { value, value };     // DTR: a byte per clock edge
    return xspi_write(XSPI1, cmd(CMD_MR_WRITE, XspiCmd::L8, false, 0), reg, two, 2);
}

static void pins_init()
{
    const uint32_t o_pins[] = { 0, 2, 3, 4 };        // NCS, DQS0, DQS1, CLK
    for (uint32_t p : o_pins) {
        gpio_set_af(GPIOO, p, HAL_N6_PSRAM_AF, GpioSpeed::VERY_HIGH, true);     // pull-ups as ST's BSP
    }
    for (uint32_t p = 0; p < 16; p++) {              // DQ0..DQ15
        gpio_set_af(GPIOP, p, HAL_N6_PSRAM_AF, GpioSpeed::VERY_HIGH, true);
    }
}

static bool find_read_latency()
{
    uint8_t pattern[32], back[32];
    for (uint32_t i = 0; i < sizeof(pattern); i++) {
        pattern[i] = uint8_t(0x3C ^ (i * 37U));
    }
    if (!xspi_write(XSPI1, cmd(CMD_WRITE, XspiCmd::L16, true, HAL_N6_PSRAM_WRITE_DCYC),
                    0, pattern, sizeof(pattern))) {
        return fail("write timeout");
    }
    int lo = -1, hi = -1;
    for (uint32_t d = HAL_N6_PSRAM_READ_DCYC_MIN; d <= HAL_N6_PSRAM_READ_DCYC_MAX; d++) {
        if (!xspi_read(XSPI1, cmd(CMD_READ, XspiCmd::L16, true, uint8_t(d)), 0, back, sizeof(back))) {
            if (!xspi_abort(XSPI1)) {
                return fail("read timeout");
            }
            continue;
        }
        bool same = true;
        for (uint32_t i = 0; i < sizeof(back); i++) {
            same = same && back[i] == pattern[i];
        }
        if (same) {
            if (lo < 0) {
                lo = int(d);
            }
            hi = int(d);
        }
    }
    if (lo < 0) {
        return fail("no read latency gives back the written data");
    }
    _dcyc_lo = uint8_t(lo);
    _dcyc_hi = uint8_t(hi);
    return true;
}

static bool self_test()
{
    // 64 KiB of 32-bit words, then bytes (checks the data mask)
    volatile uint32_t *w = reinterpret_cast<volatile uint32_t *>(PSRAM_BASE);
    constexpr uint32_t words = 64U * 1024U / 4U;
    for (uint32_t i = 0; i < words; i++) {
        w[i] = i * 0x9E3779B9U;
    }
    for (uint32_t i = 0; i < words; i++) {
        if (w[i] != i * 0x9E3779B9U) {
            return fail("data test failed");
        }
    }
    volatile uint8_t *b = reinterpret_cast<volatile uint8_t *>(PSRAM_BASE);
    for (uint32_t i = 0; i < 256; i++) {
        b[i * 3U] = uint8_t(i);
    }
    for (uint32_t i = 0; i < 256; i++) {
        if (b[i * 3U] != uint8_t(i)) {
            return fail("byte write test failed (data mask)");
        }
    }

    // address lines: one word at each power of two, all different
    constexpr uint32_t size = 1UL << HAL_N6_PSRAM_SIZE_LOG2;
    w[0] = 0xFFFFFFFFU;
    for (uint32_t off = 4; off < size; off <<= 1) {
        w[off / 4U] = off;
    }
    if (w[0] != 0xFFFFFFFFU) {
        return fail("address test failed at 0");
    }
    for (uint32_t off = 4; off < size; off <<= 1) {
        if (w[off / 4U] != off) {
            return fail("address test failed (address line stuck or shorted)");
        }
    }
    return true;
}

bool psram_init()
{
    // ports O and P are supplied by VDDIO2, 1.8 V on the board
    PWR->SVMCR3 |= PWR_SVMCR3_VDDIO2VRSEL_Msk;
    PWR->SVMCR3 |= PWR_SVMCR3_VDDIO2SV_Msk;

    RCC->AHB5ENSR = RCC_AHB5ENSR_XSPI1ENS_Msk | RCC_AHB5ENSR_XSPIMENS_Msk;
    (void)RCC->AHB5ENR;
    set_field(RCC->CCIPR6, RCC_CCIPR6_XSPI1SEL_Msk, RCC_CCIPR6_XSPI1SEL_Pos, 0U);   // HCLK
    // controller and I/O manager back to reset state (first XSPI user at boot)
    RCC->AHB5RSTSR = RCC_AHB5RSTSR_XSPI1RSTS_Msk | RCC_AHB5RSTSR_XSPIMRSTS_Msk;
    (void)RCC->AHB5RSTR;
    RCC->AHB5RSTCR = RCC_AHB5RSTCR_XSPI1RSTC_Msk | RCC_AHB5RSTCR_XSPIMRSTC_Msk;
    XSPIM->CR = 0;          // direct mode: XSPI1 on port 1, XSPI2 on port 2
    pins_init();

    // 50 MHz unless the VDDIO2 high-speed I/O fuse is set
    const uint32_t presc = xspi_prescaler_for_io(HAL_N6_PSRAM_PRESCALER, OTP_HSLV_VDDIO2);
    _clock_hz = hclk_hz() / (presc + 1U);
    // refresh: release CS at least every 2 us
    const uint32_t clk_mhz = _clock_hz / 1000000U;
    xspi_setup(XSPI1,
               (6U << XSPI_DCR1_MTYP_Pos) |                                   // AP Memory 16-bit
               ((HAL_N6_PSRAM_SIZE_LOG2 - 1U) << XSPI_DCR1_DEVSIZE_Pos) |
               (4U << XSPI_DCR1_CSHT_Pos),                                    // CS high 5 cycles
               presc,
               14U,                                                           // 16 KiB boundary
               2U * clk_mhz - 4U,
               true);

    if (!xspi_write(XSPI1, cmd(CMD_RESET, XspiCmd::NONE, false, 0), 0, nullptr, 0)) {
        return fail("reset timeout");
    }
    spin_us(10);
    if (!mr_write(0, HAL_N6_PSRAM_MR0) ||
        !mr_write(4, HAL_N6_PSRAM_MR4) ||
        !mr_write(8, HAL_N6_PSRAM_MR8)) {
        return fail("mode register write timeout");
    }
    if (!find_read_latency()) {
        return false;
    }
    const XspiCmd rd = cmd(CMD_READ, XspiCmd::L16, true, _dcyc_lo);
    const XspiCmd wr = cmd(CMD_WRITE, XspiCmd::L16, true, HAL_N6_PSRAM_WRITE_DCYC);  // DQS = data mask
    if (!xspi_memory_mapped(XSPI1, rd, &wr)) {
        return fail("memory-mapped mode");
    }
    return self_test();
}

#else
bool psram_init() { return false; }
const char *psram_error() { return "disabled"; }
uint8_t psram_read_dcyc_lo() { return 0; }
uint8_t psram_read_dcyc_hi() { return 0; }
uint32_t psram_clock_hz() { return 0; }
#endif

} // namespace HALN6

#endif
