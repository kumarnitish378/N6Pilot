// SPDX-License-Identifier: GPL-3.0-or-later
/*
  microSD card on SDMMC2 (the STM32N6570-DK slot), registers only.

  Follows the sequence of ST's SD driver (stm32n6xx_hal_sd.c, ll_sdmmc.c)
  and board code (stm32n6570_discovery_sd.c):
    RIF: SDMMC2 is a secure bus master (index 3) with secure registers (1/22)
    VDDIO5 valid (the slot's I/O supply), kernel clock HCLK, reset, pins
    400 kHz, power on, CMD0, CMD8 (v2 card?), ACMD41 until ready (SDHC?),
    CMD2, CMD3 (address), CMD9 (CSD: size), CMD7 (select), CMD16 (512),
    ACMD6 (4-bit bus), then the data clock (25 MHz, default speed)
  Data: the internal DMA (IDMA) moves whole blocks to / from a bounce buffer
  in non-cached RAM; CMD17/18 read, CMD24/25 write, CMD12 ends a multi-block
  transfer, CMD13 waits until the card has finished programming.
  The DATAEND / error interrupt wakes the waiting thread.

  Only SD cards (SDSC, SDHC, SDXC); no MMC / eMMC, no UHS-I (1.8 V) modes.

  UNTESTED on hardware.
 */
#include "sdcard.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6 && HAL_N6_SDCARD_ENABLED

#include "n6_regs.h"
#include <stdio.h>
#include <string.h>

namespace HALN6 {

static constexpr uint32_t BLOCK = 512U;
static constexpr uint32_t BOUNCE_BLOCKS = 32U;                      // 16 KiB
HAL_NOCACHE_SECTION alignas(32) static uint8_t bounce[BOUNCE_BLOCKS * BLOCK];

static constexpr uint32_t INIT_CLOCK_HZ = 400000U;

static constexpr uint32_t CMD_FLAGS = SDMMC_STA_CCRCFAIL | SDMMC_STA_CTIMEOUT | SDMMC_STA_CMDREND |
                                      SDMMC_STA_CMDSENT | SDMMC_STA_BUSYD0END;
static constexpr uint32_t DATA_ERRORS = SDMMC_STA_DCRCFAIL | SDMMC_STA_DTIMEOUT | SDMMC_STA_TXUNDERR |
                                        SDMMC_STA_RXOVERR | SDMMC_STA_IDMATE;
static constexpr uint32_t DATA_FLAGS = DATA_ERRORS | SDMMC_STA_DATAEND | SDMMC_STA_DHOLD | SDMMC_STA_DBCKEND |
                                       SDMMC_STA_DABORT | SDMMC_STA_IDMABTC;
// interrupts that end a data transfer (MASK bits sit where the STA bits are)
static constexpr uint32_t DATA_IRQS = SDMMC_MASK_DATAENDIE | SDMMC_MASK_DCRCFAILIE | SDMMC_MASK_DTIMEOUTIE |
                                      SDMMC_MASK_TXUNDERRIE | SDMMC_MASK_RXOVERRIE;

// card status (R1) error bits, as ST's SDMMC_OCR_ERRORBITS
static constexpr uint32_t R1_ERRORS = 0xFDFFE008U;
static constexpr uint32_t R1_OUT_OF_RANGE = 1UL << 31;
static constexpr uint32_t R1_READY_FOR_DATA = 1UL << 8;
static constexpr uint32_t R1_STATE_TRAN = 4U;
// R6 (CMD3) status bits: COM_CRC_ERROR, ILLEGAL_COMMAND, ERROR
static constexpr uint32_t R6_ERRORS = 0xE000U;

static constexpr uint32_t ACMD41_ARG = 0x80100000U;     // 3.2..3.4 V window (ST: SDMMC_VOLTAGE_WINDOW_SD)
static constexpr uint32_t OCR_BUSY_DONE = 1UL << 31;
static constexpr uint32_t OCR_CCS = 1UL << 30;          // card capacity status: SDHC / SDXC

static constexpr uint32_t CMD_TIMEOUT_US = 100000U;      // command / response
static constexpr uint32_t BUSY_TIMEOUT_US = 1000000U;   // R1b busy, programming
static constexpr uint32_t DATA_TIMEOUT_MS = 1000U;

static constexpr uint32_t clkdiv_for(uint32_t kernel_hz, uint32_t want_hz)
{
    // SDMMC_CK = kernel / (2 * CLKDIV)
    return (kernel_hz + 2U * want_hz - 1U) / (2U * want_hz);
}

static void sleep_ms(uint32_t ms)
{
    NP_HAL::get_HAL().scheduler->delay(ms);
}

bool SDCard::present() const
{
#ifdef HAL_N6_SDCARD_DETECT_PORT
    static bool pin_ready;
    if (!pin_ready) {
        // port N is on VDDIO3 (also done by the flash start-up)
        PWR->SVMCR3 |= PWR_SVMCR3_VDDIO3SV_Msk;
        gpio_set_input(HAL_N6_SDCARD_DETECT_PORT, HAL_N6_SDCARD_DETECT_PIN, false);
        pin_ready = true;
        spin_us(10);
    }
    return !gpio_read(HAL_N6_SDCARD_DETECT_PORT, HAL_N6_SDCARD_DETECT_PIN);
#else
    return true;
#endif
}

void SDCard::hw_init()
{
    if (!_hw_up) {
        rif_master_secure(3U);          // IDMA: secure, privileged, CID 1
        rif_slave_secure(1U, 22U);
        PWR->SVMCR2 |= PWR_SVMCR2_VDDIO5SV_Msk;     // ports C / E pins of the slot
        set_field(RCC->CCIPR8, RCC_CCIPR8_SDMMC2SEL_Msk, RCC_CCIPR8_SDMMC2SEL_Pos, 0U);  // HCLK
        RCC->AHB5ENSR = RCC_AHB5ENSR_SDMMC2ENS_Msk;
        (void)RCC->AHB5ENR;
        static const struct { GPIO_TypeDef *port; uint8_t pin; } pins[] = { HAL_N6_SDCARD_PINS };
        for (const auto &p : pins) {
            gpio_set_af(p.port, p.pin, HAL_N6_SDCARD_AF, GpioSpeed::VERY_HIGH, true);
        }
        irq_attach(SDMMC2_IRQn, irq, this, 6);
        _hw_up = true;
    }
    // reset: a clean controller for every (re)initialisation
    RCC->AHB5RSTSR = RCC_AHB5RSTSR_SDMMC2RSTS_Msk;
    (void)RCC->AHB5RSTR;
    RCC->AHB5RSTCR = RCC_AHB5RSTCR_SDMMC2RSTC_Msk;
    (void)RCC->AHB5RSTR;
}

void SDCard::irq(void *arg)
{
    SDCard *self = static_cast<SDCard *>(arg);
    self->_irq_sta = SDMMC2->STA;
    SDMMC2->MASK = 0;               // one wake-up per transfer; the thread clears the flags
    self->_data_done.signal_ISR();
}

bool SDCard::fail(const char *what)
{
    snprintf(_info, sizeof(_info), "%s", what);
    return false;
}

/*
  Sends one command and waits for its response, as ST's SDMMC_SendCommand +
  SDMMC_GetCmdRespX. cmd_bits: CMDTRANS (the command starts a data transfer)
  or CMDSTOP (CMD12).
 */
bool SDCard::cmd(uint32_t index, uint32_t arg, Resp r, uint32_t cmd_bits)
{
    SDMMC_TypeDef *const sd = SDMMC2;
    uint32_t waitresp = 0U;                 // no response
    if (r == Resp::R2) {
        waitresp = 3U;                      // long
    } else if (r != Resp::NONE) {
        waitresp = 1U;                      // short (R3: its CRC field is all ones, ignored below)
    }

    sd->ICR = CMD_FLAGS;
    if (cmd_bits != 0U) {
        sd->CMD = cmd_bits;                 // CMDTRANS / CMDSTOP before the command starts
    }
    sd->ARG = arg;
    sd->CMD = cmd_bits | (index << SDMMC_CMD_CMDINDEX_Pos) | (waitresp << SDMMC_CMD_WAITRESP_Pos) |
              SDMMC_CMD_CPSMEN;

    const uint32_t done = r == Resp::NONE ? SDMMC_STA_CMDSENT
                                          : (SDMMC_STA_CCRCFAIL | SDMMC_STA_CMDREND | SDMMC_STA_CTIMEOUT |
                                             SDMMC_STA_BUSYD0END);
    const bool busy = r == Resp::R1B || r == Resp::R1B_STOP;
    const uint32_t limit = busy ? BUSY_TIMEOUT_US : CMD_TIMEOUT_US;
    const uint64_t t0 = NP_HAL::micros64();
    uint32_t sta;
    for (;;) {
        sta = sd->STA;
        if ((sta & done) != 0U && (sta & SDMMC_STA_CPSMACT) == 0U) {
            break;
        }
        const uint64_t dt = NP_HAL::micros64() - t0;
        if (dt > limit) {
            sd->ICR = CMD_FLAGS;
            return fail("command timeout");
        }
        if (dt > 500U) {
            sleep_ms(1);            // a long busy phase: let other threads run
        }
    }
    sd->ICR = CMD_FLAGS;
    if ((sta & SDMMC_STA_CTIMEOUT) != 0U) {
        return fail("no response");
    }
    if ((sta & SDMMC_STA_CCRCFAIL) != 0U && r != Resp::R3) {
        return fail("response CRC error");
    }
    _resp[0] = sd->RESP1;
    _resp[1] = sd->RESP2;
    _resp[2] = sd->RESP3;
    _resp[3] = sd->RESP4;

    switch (r) {
    case Resp::R1:
    case Resp::R1B:
    case Resp::R1B_STOP: {
        if ((sd->RESPCMD & SDMMC_RESPCMD_RESPCMD_Msk) != index) {
            return fail("response to another command");
        }
        // CMD12 after reading the last blocks of the card reports OUT_OF_RANGE: not an error
        const uint32_t errors = R1_ERRORS & (r == Resp::R1B_STOP ? ~R1_OUT_OF_RANGE : 0xFFFFFFFFU);
        if ((_resp[0] & errors) != 0U) {
            return fail("card status error");
        }
        return true;
    }
    case Resp::R6:
        if ((sd->RESPCMD & SDMMC_RESPCMD_RESPCMD_Msk) != index || (_resp[0] & R6_ERRORS) != 0U) {
            return fail("CMD3 error");
        }
        return true;
    case Resp::R7:
        return (sd->RESPCMD & SDMMC_RESPCMD_RESPCMD_Msk) == index;
    case Resp::NONE:
    case Resp::R2:
    case Resp::R3:
        return true;
    }
    return true;
}

bool SDCard::app_cmd(uint32_t index, uint32_t arg, Resp r)
{
    return cmd(55U, _rca << 16, Resp::R1) && cmd(index, arg, r);
}

bool SDCard::identify()
{
    SDMMC_TypeDef *const sd = SDMMC2;
    const uint32_t kernel_hz = hclk_hz();

    // 400 kHz, 1-bit, rising edge, no power save, no flow control; power on,
    // then 1 ms + 74 clocks before the first command
    sd->POWER = 0;
    sd->CLKCR = clkdiv_for(kernel_hz, INIT_CLOCK_HZ) << SDMMC_CLKCR_CLKDIV_Pos;
    sd->POWER = 3U << SDMMC_POWER_PWRCTRL_Pos;
    sleep_ms(2);

    _rca = 0;
    if (!cmd(0U, 0U, Resp::NONE)) {
        return fail("CMD0 failed");
    }
    // CMD8: a v2 card echoes the check pattern; v1 cards do not answer
    const bool v2 = cmd(8U, 0x1AAU, Resp::R7) && (_resp[0] & 0xFFFU) == 0x1AAU;

    const uint64_t t0 = NP_HAL::micros64();
    for (;;) {
        if (!app_cmd(41U, ACMD41_ARG | (v2 ? OCR_CCS : 0U), Resp::R3)) {
            return fail("ACMD41 failed (not an SD card?)");
        }
        if ((_resp[0] & OCR_BUSY_DONE) != 0U) {
            break;
        }
        if (NP_HAL::micros64() - t0 > 1000000U) {
            return fail("card stays busy (ACMD41)");
        }
        sleep_ms(2);
    }
    _high_capacity = v2 && (_resp[0] & OCR_CCS) != 0U;

    if (!cmd(2U, 0U, Resp::R2) || !cmd(3U, 0U, Resp::R6)) {
        return fail("CMD2/CMD3 failed");
    }
    _rca = _resp[0] >> 16;
    if (!cmd(9U, _rca << 16, Resp::R2)) {
        return fail("CMD9 failed");
    }
    // CSD: RESP1 = bits 127..96, RESP2 = 95..64, RESP3 = 63..32, RESP4 = 31..0
    const uint32_t csd_structure = _resp[0] >> 30;
    if (csd_structure == 1U) {
        // v2: C_SIZE [69:48], capacity (C_SIZE + 1) * 512 KiB
        const uint32_t c_size = ((_resp[1] & 0x3FU) << 16) | (_resp[2] >> 16);
        _sectors = (c_size + 1U) * 1024U;
    } else if (csd_structure == 0U) {
        // v1: (C_SIZE + 1) * 2^(C_SIZE_MULT + 2) * 2^READ_BL_LEN bytes
        const uint32_t c_size = ((_resp[1] & 0x3FFU) << 2) | (_resp[2] >> 30);
        const uint32_t mult = (_resp[2] >> 15) & 7U;
        const uint32_t bl_len = (_resp[1] >> 16) & 0xFU;
        _sectors = ((c_size + 1U) << (mult + 2U + bl_len)) / BLOCK;
    } else {
        return fail("unknown CSD version");
    }

    if (!cmd(7U, _rca << 16, Resp::R1B) || !cmd(16U, BLOCK, Resp::R1)) {
        return fail("CMD7/CMD16 failed");
    }
    uint32_t widbus = 0U;
    if (HAL_N6_SDCARD_BUS_WIDTH == 4U) {
        if (!app_cmd(6U, 2U, Resp::R1)) {
            return fail("ACMD6 (4-bit bus) failed");
        }
        widbus = 1U;
    }
    const uint32_t div = clkdiv_for(kernel_hz, HAL_N6_SDCARD_CLOCK_HZ);
    sd->CLKCR = (div << SDMMC_CLKCR_CLKDIV_Pos) | (widbus << SDMMC_CLKCR_WIDBUS_Pos);
    _clock_hz = div == 0U ? kernel_hz : kernel_hz / (2U * div);
    return true;
}

bool SDCard::init()
{
    _ready = false;
    _sectors = 0;
    if (!present()) {
        return fail("no card");
    }
    hw_init();
    if (!identify()) {
        SDMMC2->POWER = 0;
        return false;
    }
    _ready = true;
    const uint32_t mib = _sectors / 2048U;
    snprintf(_info, sizeof(_info), "%s, %lu MiB, %lu-bit bus, %lu MHz", _high_capacity ? "SDHC/SDXC" : "SDSC",
             (unsigned long)mib, (unsigned long)(HAL_N6_SDCARD_BUS_WIDTH == 4U ? 4U : 1U),
             (unsigned long)(_clock_hz / 1000000U));
    return true;
}

bool SDCard::wait_transfer_state()
{
    // CMD13 until the card is back in "tran" and ready for data (done programming)
    const uint64_t t0 = NP_HAL::micros64();
    for (;;) {
        if (cmd(13U, _rca << 16, Resp::R1) && ((_resp[0] >> 9) & 0xFU) == R1_STATE_TRAN &&
            (_resp[0] & R1_READY_FOR_DATA) != 0U) {
            return true;
        }
        if (NP_HAL::micros64() - t0 > BUSY_TIMEOUT_US) {
            return fail("card stays busy");
        }
        sleep_ms(1);
    }
}

// one IDMA transfer of up to BOUNCE_BLOCKS blocks through the bounce buffer
bool SDCard::transfer(uint32_t sector, uint32_t count, bool to_card)
{
    SDMMC_TypeDef *const sd = SDMMC2;
    sd->DCTRL = 0;
    sd->ICR = DATA_FLAGS | CMD_FLAGS;
    sd->DTIMER = _clock_hz;                 // card clocks: ~1 s
    sd->DLEN = count * BLOCK;
    sd->DCTRL = (9U << SDMMC_DCTRL_DBLOCKSIZE_Pos) | (to_card ? 0U : SDMMC_DCTRL_DTDIR);  // 512-byte blocks
    sd->IDMABASER = uint32_t(reinterpret_cast<uintptr_t>(bounce));
    sd->IDMACTRL = SDMMC_IDMA_IDMAEN;       // single buffer
    _irq_sta = 0;
    _data_done.wait(0);                     // drop a stale signal
    sd->MASK = DATA_IRQS;

    const uint32_t addr = _high_capacity ? sector : sector * BLOCK;
    const uint32_t index = to_card ? (count > 1U ? 25U : 24U) : (count > 1U ? 18U : 17U);
    bool ok = cmd(index, addr, Resp::R1, SDMMC_CMD_CMDTRANS);
    if (ok) {
        ok = _data_done.wait(DATA_TIMEOUT_MS);
        if (!ok) {
            fail("data timeout");
        }
    }
    sd->MASK = 0;
    const uint32_t sta = sd->STA | _irq_sta;
    sd->CMD = 0;                            // CMDTRANS off
    if (ok && ((sta & DATA_ERRORS) != 0U || (sta & SDMMC_STA_DATAEND) == 0U)) {
        ok = fail((sta & SDMMC_STA_DCRCFAIL) != 0U ? "data CRC error" : "data error");
    }
    // multi-block transfers end with CMD12; so does any failed transfer
    if (count > 1U || !ok) {
        if (!cmd(12U, 0U, Resp::R1B_STOP, SDMMC_CMD_CMDSTOP) && ok) {
            ok = false;
        }
        sd->CMD = 0;                        // CMDSTOP off
    }
    sd->DLEN = 0;
    sd->DCTRL = 0;
    sd->IDMACTRL = 0;
    sd->ICR = DATA_FLAGS | CMD_FLAGS;
    if (to_card || !ok) {
        if (!wait_transfer_state()) {
            ok = false;
        }
    }
    return ok;
}

bool SDCard::read(uint32_t sector, uint8_t *buf, uint32_t count)
{
    if (!_ready || count == 0U || uint64_t(sector) + count > _sectors) {
        return false;
    }
    while (count > 0U) {
        const uint32_t n = MIN_U32(count, BOUNCE_BLOCKS);
        if (!transfer(sector, n, false)) {
            return false;
        }
        memcpy(buf, bounce, n * BLOCK);
        buf += n * BLOCK;
        sector += n;
        count -= n;
    }
    return true;
}

bool SDCard::write(uint32_t sector, const uint8_t *buf, uint32_t count)
{
    if (!_ready || count == 0U || uint64_t(sector) + count > _sectors) {
        return false;
    }
    while (count > 0U) {
        const uint32_t n = MIN_U32(count, BOUNCE_BLOCKS);
        memcpy(bounce, buf, n * BLOCK);
        __DSB();
        if (!transfer(sector, n, true)) {
            return false;
        }
        buf += n * BLOCK;
        sector += n;
        count -= n;
    }
    return true;
}

} // namespace HALN6

#endif
