// SPDX-License-Identifier: GPL-3.0-or-later
/*
  GPDMA1 channel allocation. The firmware runs in the secure state, so each
  channel is made secure and privileged and its transfers carry the secure
  attribute (CTR1 SSEC/DSEC, set by the drivers). Port use follows ST's
  examples: port 0 for peripherals, port 1 for memory. UNTESTED on hardware.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "n6_regs.h"

namespace HALN6 {

static constexpr uint32_t NUM_CHANNELS = 16;
static uint32_t used_mask;

DMA_Channel_TypeDef *dma_alloc(IRQn_Type &irq)
{
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    uint32_t ch = 0;
    while (ch < NUM_CHANNELS && (used_mask & (1UL << ch)) != 0) {
        ch++;
    }
    if (ch < NUM_CHANNELS) {
        used_mask |= 1UL << ch;
    }
    __set_PRIMASK(primask);
    if (ch == NUM_CHANNELS) {
        return nullptr;
    }

    RCC->AHB1ENSR = RCC_AHB1ENSR_GPDMA1ENS_Msk;
    (void)RCC->AHB1ENR;
    GPDMA1->SECCFGR |= 1UL << ch;
    GPDMA1->PRIVCFGR |= 1UL << ch;

    DMA_Channel_TypeDef *c = reinterpret_cast<DMA_Channel_TypeDef *>(GPDMA1_Channel0_BASE + ch * 0x80U);
    c->CCR = DMA_CCR_RESET_Msk;
    c->CFCR = 0x7F00U;
    irq = IRQn_Type(GPDMA1_Channel0_IRQn + int(ch));
    return c;
}

static constexpr uintptr_t LINE = 32U;

void dcache_clean(const void *addr, size_t len)
{
    const uintptr_t a = uintptr_t(addr) & ~(LINE - 1U);
    const uintptr_t e = uintptr_t(addr) + len;
    SCB_CleanDCache_by_Addr(reinterpret_cast<void *>(a), int32_t(e - a));
}

void dcache_invalidate(const void *addr, size_t len)
{
    // only for buffers the CPU never writes (DMA destinations), so whole
    // lines may be dropped
    const uintptr_t a = uintptr_t(addr) & ~(LINE - 1U);
    const uintptr_t e = uintptr_t(addr) + len;
    SCB_InvalidateDCache_by_Addr(reinterpret_cast<void *>(a), int32_t(e - a));
}

} // namespace HALN6

#endif
