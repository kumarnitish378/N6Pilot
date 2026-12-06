// SPDX-License-Identifier: GPL-3.0-or-later
// RIF helpers: bus masters and peripheral registers secure + privileged, CID 1
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "n6_regs.h"

namespace HALN6 {

static constexpr uint32_t RIF_CID1 = 1U;

static void rifsc_clock()
{
    RCC->AHB3ENSR = RCC_AHB3ENSR_RIFSCENS_Msk;
    (void)RCC->AHB3ENR;
}

void rif_master_secure(uint32_t master_index)
{
    rifsc_clock();
    uint32_t attr = RIFSC->RIMC_ATTRx[master_index];
    attr &= ~(RIFSC_RIMC_ATTRx_MCID_Msk | RIFSC_RIMC_ATTRx_MSEC_Msk | RIFSC_RIMC_ATTRx_MPRIV_Msk);
    attr |= (RIF_CID1 << RIFSC_RIMC_ATTRx_MCID_Pos) | RIFSC_RIMC_ATTRx_MSEC_Msk | RIFSC_RIMC_ATTRx_MPRIV_Msk;
    RIFSC->RIMC_ATTRx[master_index] = attr;
}

void rif_slave_secure(uint32_t reg, uint32_t bit)
{
    rifsc_clock();
    RIFSC->RISC_SECCFGRx[reg] |= 1UL << bit;
    RIFSC->RISC_PRIVCFGRx[reg] |= 1UL << bit;
}

} // namespace HALN6

#endif
