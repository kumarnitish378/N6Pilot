// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "xspi.h"

extern uint32_t SystemCoreClock;

namespace HALN6 {

void spin_us(uint32_t us)
{
    const uint32_t start = DWT->CYCCNT;
    const uint32_t cycles = us * (SystemCoreClock / 1000000U);
    while (DWT->CYCCNT - start < cycles) {
    }
}

uint32_t XspiCmd::ccr() const
{
    uint32_t v = (uint32_t(imode) << XSPI_CCR_IMODE_Pos) | (uint32_t(isize) << XSPI_CCR_ISIZE_Pos) |
                 (uint32_t(admode) << XSPI_CCR_ADMODE_Pos) | (uint32_t(adsize) << XSPI_CCR_ADSIZE_Pos) |
                 (uint32_t(dmode) << XSPI_CCR_DMODE_Pos);
    if (idtr) {
        v |= XSPI_CCR_IDTR;
    }
    if (addtr) {
        v |= XSPI_CCR_ADDTR;
    }
    if (ddtr) {
        v |= XSPI_CCR_DDTR;
    }
    if (dqs) {
        v |= XSPI_CCR_DQSE;
    }
    return v;
}

void xspi_setup(XSPI_TypeDef *x, uint32_t dcr1, uint32_t prescaler, uint32_t csbound,
                uint32_t refresh, bool dhqc)
{
    x->CR = 0;
    x->DCR1 = dcr1;
    x->DCR2 = prescaler << XSPI_DCR2_PRESCALER_Pos;
    x->DCR3 = csbound << XSPI_DCR3_CSBOUND_Pos;
    x->DCR4 = refresh << XSPI_DCR4_REFRESH_Pos;
    x->TCR = dhqc ? XSPI_TCR_DHQC : 0U;
    x->FCR = XSPI_FCR_CTEF | XSPI_FCR_CTCF;
    x->CR = XSPI_CR_EN;
}

void xspi_set_prescaler(XSPI_TypeDef *x, uint32_t prescaler)
{
    wait_bits(x->SR, XSPI_SR_BUSY, 0U);
    x->DCR2 = prescaler << XSPI_DCR2_PRESCALER_Pos;
}

int otp_hslv(uint32_t mask)
{
    static constexpr uint32_t WORD = 124U;
    RCC->APB4ENSR2 = RCC_APB4ENSR2_BSECENS_Msk | RCC_APB4ENSR2_SYSCFGENS_Msk;
    (void)RCC->APB4ENR2;
    if ((BSEC->SRLOCKx[WORD / 32U] & (1UL << (WORD % 32U))) == 0U) {
        // reload the word from the fuses (not a programming operation:
        // PROG and PPLOCK stay clear)
        set_field(BSEC->OTPCR, BSEC_OTPCR_PPLOCK_Msk | BSEC_OTPCR_PROG_Msk | BSEC_OTPCR_ADDR_Msk, 0U, WORD);
        if (!wait_bits(BSEC->OTPSR, BSEC_OTPSR_BUSY_Msk, 0U) ||
            (BSEC->OTPSR & (BSEC_OTPSR_DISTURBF_Msk | BSEC_OTPSR_DEDF_Msk | BSEC_OTPSR_AMEF_Msk)) != 0U) {
            return -1;
        }
    }
    return (BSEC->FVRw[WORD] & mask) != 0U ? 1 : 0;
}

uint32_t xspi_prescaler_for_io(uint32_t wanted, uint32_t hslv_mask)
{
    // without the fuse: at most 50 MHz, ST's setting for unfused boards
    const uint32_t slow = (hclk_hz() + 50000000U - 1U) / 50000000U - 1U;
    return otp_hslv(hslv_mask) == 1 ? wanted : MAX_U32(wanted, slow);
}

static bool wait_tc(XSPI_TypeDef *x)
{
    if (!wait_bits(x->SR, XSPI_SR_TCF, XSPI_SR_TCF)) {
        return false;
    }
    x->FCR = XSPI_FCR_CTCF;
    return true;
}

/*
  The transfer starts on the last register write the command needs: AR when
  there is an address, else IR (no data) or the first DR write (data).
 */
static bool start(XSPI_TypeDef *x, uint32_t fmode, const XspiCmd &c, uint32_t addr, uint32_t len)
{
    if (!wait_bits(x->SR, XSPI_SR_BUSY, 0U)) {
        return false;
    }
    set_field(x->CR, XSPI_CR_FMODE_Msk, XSPI_CR_FMODE_Pos, fmode);
    if (len) {
        x->DLR = len - 1U;
    }
    x->TCR = (x->TCR & XSPI_TCR_DHQC) | (uint32_t(c.dummy) << XSPI_TCR_DCYC_Pos);
    XspiCmd cc = c;
    if (len == 0) {
        cc.dmode = XspiCmd::NONE;
        cc.ddtr = false;
        cc.dqs = false;
    }
    x->CCR = cc.ccr();
    x->IR = c.instruction;
    if (c.admode != XspiCmd::NONE) {
        x->AR = addr;
    }
    return true;
}

bool xspi_write(XSPI_TypeDef *x, const XspiCmd &c, uint32_t addr, const uint8_t *data, uint32_t len)
{
    if (len > 32 || !start(x, 0U, c, addr, len)) {
        return false;
    }
    volatile uint8_t *dr8 = reinterpret_cast<volatile uint8_t *>(&x->DR);
    for (uint32_t i = 0; i < len; i++) {
        *dr8 = data[i];
    }
    return wait_tc(x);
}

bool xspi_read(XSPI_TypeDef *x, const XspiCmd &c, uint32_t addr, uint8_t *data, uint32_t len)
{
    if (len == 0 || len > 32 || !start(x, 1U, c, addr, len) || !wait_tc(x)) {
        return false;
    }
    volatile uint8_t *dr8 = reinterpret_cast<volatile uint8_t *>(&x->DR);
    for (uint32_t i = 0; i < len; i++) {
        data[i] = *dr8;
    }
    return true;
}

bool xspi_abort(XSPI_TypeDef *x)
{
    x->CR |= XSPI_CR_ABORT;
    return wait_bits(x->CR, XSPI_CR_ABORT, 0U) && wait_bits(x->SR, XSPI_SR_BUSY, 0U);
}

bool xspi_memory_mapped(XSPI_TypeDef *x, const XspiCmd &rd, const XspiCmd *wr)
{
    if (!wait_bits(x->SR, XSPI_SR_BUSY, 0U)) {
        return false;
    }
    x->TCR = (x->TCR & XSPI_TCR_DHQC) | (uint32_t(rd.dummy) << XSPI_TCR_DCYC_Pos);
    x->CCR = rd.ccr();
    x->IR = rd.instruction;
    if (wr != nullptr) {
        x->WTCR = uint32_t(wr->dummy) << XSPI_WTCR_DCYC_Pos;
        x->WCCR = wr->ccr();
        x->WIR = wr->instruction;
    }
    set_field(x->CR, XSPI_CR_FMODE_Msk, XSPI_CR_FMODE_Pos, 3U);
    return true;
}

} // namespace HALN6

#endif
