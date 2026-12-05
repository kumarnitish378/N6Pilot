// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Neural-ART NPU: clocks, reset, bus security and its AXI cache (CACHEAXI).

  The NPU itself is driven by ST's runtime (ll_aton) linked into the
  NP_NPU_NeuralART backend. That runtime calls the npu_cache_* and
  mcu_cache_* functions below, which N6Pilot implements on the registers
  (no vendor HAL).

  UNTESTED on hardware.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "n6_regs.h"

namespace HALN6 {

#if HAL_N6_NPU_ENABLED

static bool _npu_cache_on;

// RIF: the NPU (bus master 1) and its registers (RISC slave 3/10) secure and
// privileged, like the firmware, so the NPU can reach secure memory
static constexpr uint32_t RIF_MASTER_NPU = 1U;
static constexpr uint32_t RISC_NPU_REG = 3U;
static constexpr uint32_t RISC_NPU_BIT = 10U;
static constexpr uint32_t RIF_CID1 = 1U;

bool npu_hw_init()
{
    // NPU clock and reset
    RCC->AHB5ENSR = RCC_AHB5ENSR_NPUENS_Msk;
    (void)RCC->AHB5ENR;
    RCC->AHB5RSTSR = RCC_AHB5RSTSR_NPURSTS_Msk;
    __DSB();
    RCC->AHB5RSTCR = RCC_AHB5RSTCR_NPURSTC_Msk;

    // NPU cache: RAM + controller clocks, reset
    RCC->MEMENSR = RCC_MEMENSR_CACHEAXIRAMENS_Msk;
    RCC->AHB5ENSR = RCC_AHB5ENSR_CACHEAXIENS_Msk;
    (void)RCC->AHB5ENR;
    RCC->AHB5RSTSR = RCC_AHB5RSTSR_CACHEAXIRSTS_Msk;
    __DSB();
    RCC->AHB5RSTCR = RCC_AHB5RSTCR_CACHEAXIRSTC_Msk;

    // keep the clocks the NPU needs running while the CPU sleeps in WFE
    RCC->AHB5LPENSR = RCC_AHB5LPENSR_NPULPENS_Msk | RCC_AHB5LPENSR_CACHEAXILPENS_Msk |
                      RCC_AHB5LPENSR_XSPI1LPENS_Msk | RCC_AHB5LPENSR_XSPI2LPENS_Msk;
    RCC->MEMLPENSR = RCC_MEMLPENSR_AXISRAM3LPENS_Msk | RCC_MEMLPENSR_AXISRAM4LPENS_Msk |
                     RCC_MEMLPENSR_AXISRAM5LPENS_Msk | RCC_MEMLPENSR_AXISRAM6LPENS_Msk |
                     RCC_MEMLPENSR_CACHEAXIRAMLPENS_Msk;

    // bus security
    RCC->AHB3ENSR = RCC_AHB3ENSR_RIFSCENS_Msk;
    (void)RCC->AHB3ENR;
    uint32_t attr = RIFSC->RIMC_ATTRx[RIF_MASTER_NPU];
    attr &= ~(RIFSC_RIMC_ATTRx_MCID_Msk | RIFSC_RIMC_ATTRx_MSEC_Msk | RIFSC_RIMC_ATTRx_MPRIV_Msk);
    attr |= (RIF_CID1 << RIFSC_RIMC_ATTRx_MCID_Pos) | RIFSC_RIMC_ATTRx_MSEC_Msk | RIFSC_RIMC_ATTRx_MPRIV_Msk;
    RIFSC->RIMC_ATTRx[RIF_MASTER_NPU] = attr;
    RIFSC->RISC_SECCFGRx[RISC_NPU_REG] |= 1UL << RISC_NPU_BIT;
    RIFSC->RISC_PRIVCFGRx[RISC_NPU_REG] |= 1UL << RISC_NPU_BIT;

    // cache on
    if (!wait_bits(CACHEAXI->SR, CACHEAXI_SR_BUSYF, 0U)) {
        return false;
    }
    CACHEAXI->CR1 |= CACHEAXI_CR1_EN;
    _npu_cache_on = true;

    NVIC_SetPriority(NPU0_IRQn, 5);
    return true;
}

static void npu_cache_range(uint32_t command, uint32_t start, uint32_t end)
{
    if (!_npu_cache_on || start >= end) {
        return;
    }
    if (!wait_bits(CACHEAXI->SR, CACHEAXI_SR_BUSYF | CACHEAXI_SR_BUSYCMDF, 0U)) {
        return;
    }
    CACHEAXI->FCR = CACHEAXI_FCR_CBSYENDF | CACHEAXI_FCR_CCMDENDF;
    CACHEAXI->CMDRSADDRR = start;
    CACHEAXI->CMDREADDRR = end - 1U;
    set_field(CACHEAXI->CR2, CACHEAXI_CR2_CACHECMD_Msk, CACHEAXI_CR2_CACHECMD_Pos, command);
    CACHEAXI->CR2 |= CACHEAXI_CR2_STARTCMD;
    wait_bits(CACHEAXI->SR, CACHEAXI_SR_CMDENDF, CACHEAXI_SR_CMDENDF);
}

#else
bool npu_hw_init() { return false; }
static void npu_cache_range(uint32_t, uint32_t, uint32_t) {}
#endif

} // namespace HALN6

/*
  Cache hooks called by the ST Neural-ART runtime (names and signatures are
  the runtime's). Addresses are [start, end).
 */
extern "C" {

void npu_cache_enable_clocks_and_reset(void) {}
void npu_cache_disable_clocks_and_reset(void) {}
void npu_cache_enable(void) {}
void npu_cache_disable(void) {}

void npu_cache_invalidate(void)
{
#if HAL_N6_NPU_ENABLED
    if (HALN6::wait_bits(CACHEAXI->SR, CACHEAXI_SR_BUSYF | CACHEAXI_SR_BUSYCMDF, 0U)) {
        CACHEAXI->FCR = CACHEAXI_FCR_CBSYENDF | CACHEAXI_FCR_CCMDENDF;
        CACHEAXI->CR2 &= ~CACHEAXI_CR2_CACHECMD_Msk;
        CACHEAXI->CR1 |= CACHEAXI_CR1_CACHEINV;
        HALN6::wait_bits(CACHEAXI->SR, CACHEAXI_SR_BUSYF, 0U);
    }
#endif
}

void npu_cache_clean_range(uint32_t start_addr, uint32_t end_addr)
{
    HALN6::npu_cache_range(1U, start_addr, end_addr);
}

void npu_cache_clean_invalidate_range(uint32_t start_addr, uint32_t end_addr)
{
    HALN6::npu_cache_range(3U, start_addr, end_addr);
}

void mcu_cache_invalidate(void) { SCB_InvalidateDCache(); }
void mcu_cache_clean(void) { SCB_CleanDCache(); }
void mcu_cache_clean_invalidate(void) { SCB_CleanInvalidateDCache(); }

void mcu_cache_invalidate_range(uint32_t start_addr, uint32_t end_addr)
{
    if (end_addr > start_addr) {
        SCB_InvalidateDCache_by_Addr(reinterpret_cast<void *>(start_addr), int32_t(end_addr - start_addr));
    }
}

void mcu_cache_clean_range(uint32_t start_addr, uint32_t end_addr)
{
    if (end_addr > start_addr) {
        SCB_CleanDCache_by_Addr(reinterpret_cast<void *>(start_addr), int32_t(end_addr - start_addr));
    }
}

void mcu_cache_clean_invalidate_range(uint32_t start_addr, uint32_t end_addr)
{
    if (end_addr > start_addr) {
        SCB_CleanInvalidateDCache_by_Addr(reinterpret_cast<void *>(start_addr), int32_t(end_addr - start_addr));
    }
}

} // extern "C"

#endif
