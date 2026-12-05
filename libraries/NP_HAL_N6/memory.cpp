// SPDX-License-Identifier: GPL-3.0-or-later
/*
  On-chip NPU RAM and external PSRAM.

  NPU RAM: AXISRAM3..6 (4 x 448 KiB at 0x34200000) are off after reset. They
  get their clock, are taken out of shutdown in RAMCFG and are spot-checked.

  PSRAM: AP Memory APS256XX (32 MiB, x16, 1.8 V) on XSPI1 port 1, octal
  instructions, DTR address and 16-line DTR data with DQS. Steps:
    1. VDDIO3 supply valid, pins to XSPI1, XSPIM direct mode, XSPI1 setup
    2. global reset, mode registers (latencies, x16 mode)
    3. find the read dummy cycles: write a pattern, read it back with each
       value in HAL_N6_PSRAM_READ_DCYC_MIN..MAX
    4. memory-mapped mode at 0x90000000, then a write/read test and an
       address-line test over the whole 32 MiB
  Runs before the D-cache is on, so the test reaches the device.

  UNTESTED on hardware. Values to check on a board are in board_config.h.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "n6_regs.h"

extern uint32_t SystemCoreClock;

namespace HALN6 {

static void spin_us(uint32_t us)
{
    const uint32_t start = DWT->CYCCNT;
    const uint32_t cycles = us * (SystemCoreClock / 1000000U);
    while (DWT->CYCCNT - start < cycles) {
    }
}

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

// APS256XX commands
static constexpr uint8_t CMD_READ = 0x20;       // linear burst read
static constexpr uint8_t CMD_WRITE = 0xA0;      // linear burst write
static constexpr uint8_t CMD_MR_WRITE = 0xC0;
static constexpr uint8_t CMD_RESET = 0xFF;

// XSPI line modes
static constexpr uint32_t LINES_8 = 4U;
static constexpr uint32_t LINES_16 = 5U;

static const char *_psram_error;
static uint8_t _dcyc_lo, _dcyc_hi;

const char *psram_error() { return _psram_error; }
uint8_t psram_read_dcyc_lo() { return _dcyc_lo; }
uint8_t psram_read_dcyc_hi() { return _dcyc_hi; }

static bool fail(const char *why)
{
    _psram_error = why;
    return false;
}

// 8-line SDR 8-bit instruction, 8-line DTR 32-bit address, optional DTR data
static uint32_t ccr(bool data, bool wide, bool dqs)
{
    uint32_t v = (LINES_8 << XSPI_CCR_IMODE_Pos) |
                 (LINES_8 << XSPI_CCR_ADMODE_Pos) | XSPI_CCR_ADDTR | (3U << XSPI_CCR_ADSIZE_Pos);
    if (data) {
        v |= ((wide ? LINES_16 : LINES_8) << XSPI_CCR_DMODE_Pos) | XSPI_CCR_DDTR;
        if (dqs) {
            v |= XSPI_CCR_DQSE;
        }
    }
    return v;
}

static bool wait_tc()
{
    if (!wait_bits(XSPI1->SR, XSPI_SR_TCF, XSPI_SR_TCF)) {
        return false;
    }
    XSPI1->FCR = XSPI_FCR_CTCF;
    return true;
}

static bool start(uint32_t fmode, uint8_t instr, uint32_t addr, uint32_t len,
                  uint32_t dcyc, bool wide, bool dqs)
{
    if (!wait_bits(XSPI1->SR, XSPI_SR_BUSY, 0U)) {
        return false;
    }
    set_field(XSPI1->CR, XSPI_CR_FMODE_Msk, XSPI_CR_FMODE_Pos, fmode);
    if (len) {
        XSPI1->DLR = len - 1U;
    }
    XSPI1->TCR = XSPI_TCR_DHQC | (dcyc << XSPI_TCR_DCYC_Pos);
    XSPI1->CCR = ccr(len != 0, wide, dqs);
    XSPI1->IR = instr;
    XSPI1->AR = addr;       // starts a read, or a write with no data
    return true;
}

// len <= 32: fits the 64-byte FIFO, so the whole transfer is queued at once
static bool xspi_write(uint8_t instr, uint32_t addr, const uint8_t *data, uint32_t len,
                       uint32_t dcyc, bool wide, bool dqs)
{
    if (!start(0U, instr, addr, len, dcyc, wide, dqs)) {
        return false;
    }
    volatile uint8_t *dr8 = reinterpret_cast<volatile uint8_t *>(&XSPI1->DR);
    for (uint32_t i = 0; i < len; i++) {
        *dr8 = data[i];
    }
    return wait_tc();
}

static bool xspi_read(uint8_t instr, uint32_t addr, uint8_t *data, uint32_t len,
                      uint32_t dcyc, bool wide)
{
    if (!start(1U, instr, addr, len, dcyc, wide, true) || !wait_tc()) {
        return false;
    }
    volatile uint8_t *dr8 = reinterpret_cast<volatile uint8_t *>(&XSPI1->DR);
    for (uint32_t i = 0; i < len; i++) {
        data[i] = *dr8;
    }
    return true;
}

static bool abort_transfer()
{
    XSPI1->CR |= XSPI_CR_ABORT;
    return wait_bits(XSPI1->CR, XSPI_CR_ABORT, 0U) && wait_bits(XSPI1->SR, XSPI_SR_BUSY, 0U);
}

static bool mr_write(uint8_t reg, uint8_t value)
{
    const uint8_t two[2] = { value, value };     // DTR: one byte per clock edge
    return xspi_write(CMD_MR_WRITE, reg, two, 2, 0U, false, false);
}

static void pins_init()
{
    const uint32_t o_pins[] = { 0, 2, 3, 4 };        // NCS, DQS0, DQS1, CLK
    for (uint32_t p : o_pins) {
        gpio_set_af(GPIOO, p, HAL_N6_PSRAM_AF, GpioSpeed::VERY_HIGH);
    }
    for (uint32_t p = 0; p < 16; p++) {              // DQ0..DQ15
        gpio_set_af(GPIOP, p, HAL_N6_PSRAM_AF, GpioSpeed::VERY_HIGH);
    }
}

static bool find_read_latency()
{
    uint8_t pattern[32], back[32];
    for (uint32_t i = 0; i < sizeof(pattern); i++) {
        pattern[i] = uint8_t(0x3C ^ (i * 37U));
    }
    if (!xspi_write(CMD_WRITE, 0, pattern, sizeof(pattern), HAL_N6_PSRAM_WRITE_DCYC, true, true)) {
        return fail("write timeout");
    }
    int lo = -1, hi = -1;
    for (uint32_t d = HAL_N6_PSRAM_READ_DCYC_MIN; d <= HAL_N6_PSRAM_READ_DCYC_MAX; d++) {
        if (!xspi_read(CMD_READ, 0, back, sizeof(back), d, true)) {
            if (!abort_transfer()) {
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

static bool memory_mapped(uint32_t read_dcyc)
{
    if (!wait_bits(XSPI1->SR, XSPI_SR_BUSY, 0U)) {
        return false;
    }
    XSPI1->TCR = XSPI_TCR_DHQC | (read_dcyc << XSPI_TCR_DCYC_Pos);
    XSPI1->CCR = ccr(true, true, true);
    XSPI1->IR = CMD_READ;
    XSPI1->WTCR = HAL_N6_PSRAM_WRITE_DCYC << XSPI_WTCR_DCYC_Pos;
    XSPI1->WCCR = ccr(true, true, true);        // DQS is the write data mask
    XSPI1->WIR = CMD_WRITE;
    set_field(XSPI1->CR, XSPI_CR_FMODE_Msk, XSPI_CR_FMODE_Pos, 3U);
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
    // VDDIO3 (XSPI1 port 1 pins) is 1.8 V on the board: mark the supply valid
    PWR->SVMCR3 |= PWR_SVMCR3_VDDIO3VMEN_Msk | PWR_SVMCR3_VDDIO3VRSEL_Msk;
    if (!wait_bits(PWR->SVMCR3, PWR_SVMCR3_VDDIO3RDY_Msk, PWR_SVMCR3_VDDIO3RDY_Msk)) {
        return fail("VDDIO3 not ready");
    }
    PWR->SVMCR3 |= PWR_SVMCR3_VDDIO3SV_Msk;

    RCC->AHB5ENSR = RCC_AHB5ENSR_XSPI1ENS_Msk | RCC_AHB5ENSR_XSPIMENS_Msk;
    (void)RCC->AHB5ENR;
    set_field(RCC->CCIPR6, RCC_CCIPR6_XSPI1SEL_Msk, RCC_CCIPR6_XSPI1SEL_Pos, 0U);   // HCLK
    XSPIM->CR = 0;          // direct: XSPI1 on port 1
    pins_init();

    XSPI1->CR = 0;
    XSPI1->DCR1 = (6U << XSPI_DCR1_MTYP_Pos) |                          // AP Memory, 16-bit
                  ((HAL_N6_PSRAM_SIZE_LOG2 - 1U) << XSPI_DCR1_DEVSIZE_Pos) |
                  (1U << XSPI_DCR1_CSHT_Pos);
    XSPI1->DCR2 = HAL_N6_PSRAM_PRESCALER << XSPI_DCR2_PRESCALER_Pos;
    XSPI1->DCR3 = 11U << XSPI_DCR3_CSBOUND_Pos;                         // 2 KiB rows
    XSPI1->DCR4 = HAL_N6_PSRAM_REFRESH << XSPI_DCR4_REFRESH_Pos;
    XSPI1->FCR = XSPI_FCR_CTEF | XSPI_FCR_CTCF;
    XSPI1->CR = XSPI_CR_EN;

    if (!xspi_write(CMD_RESET, 0, nullptr, 0, 0U, false, false)) {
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
    if (!memory_mapped(_dcyc_lo)) {
        return fail("memory-mapped mode");
    }
    return self_test();
}

#else
bool psram_init() { return false; }
const char *psram_error() { return "disabled"; }
uint8_t psram_read_dcyc_lo() { return 0; }
uint8_t psram_read_dcyc_hi() { return 0; }
#endif

} // namespace HALN6

#endif
