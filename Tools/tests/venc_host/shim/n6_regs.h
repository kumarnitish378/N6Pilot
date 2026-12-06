// SPDX-License-Identifier: GPL-3.0-or-later
// Host stand-in for n6_regs.h: the VENC registers and the RCC / SYSCFG bits
// venc.cpp touches are plain memory owned by the test
#pragma once
#include <stdint.h>
#include <stddef.h>

extern volatile uint32_t mock_regs[1024];
#define VENC_BASE ((uintptr_t)mock_regs)
void venc_host_write(uint32_t offset, uint32_t val);

struct MockRcc {
    uint32_t BUSENSR, BUSENR, APB4ENSR2, APB4ENR2, MEMENSR, APB5ENSR, APB5ENR, APB5RSTSR, APB5RSTR, APB5RSTCR;
};
extern MockRcc mock_rcc;
#define RCC (&mock_rcc)
struct MockSyscfg { uint32_t VENCRAMCR; };
extern MockSyscfg mock_syscfg;
#define SYSCFG (&mock_syscfg)

#define SYSCFG_VENCRAMCR_VENCRAM_EN_Msk 1u
#define RCC_BUSENSR_APB5ENS_Msk (1u << 12)
#define RCC_APB4ENSR2_SYSCFGENS_Msk 1u
#define RCC_MEMENSR_VENCRAMENS_Msk (1u << 11)
#define RCC_APB5ENSR_VENCENS_Msk (1u << 5)
#define RCC_APB5RSTSR_VENCRSTS_Msk (1u << 5)
#define RCC_APB5RSTCR_VENCRSTC_Msk (1u << 5)
static inline void __DSB() {}

namespace HALN6 {
void rif_master_secure(uint32_t master_index);
void rif_slave_secure(uint32_t reg, uint32_t bit);
void dcache_clean(const void *addr, size_t len);
}
