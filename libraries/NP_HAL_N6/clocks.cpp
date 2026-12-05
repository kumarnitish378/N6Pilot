// SPDX-License-Identifier: GPL-3.0-or-later
/*
  STM32N6 clock tree.

    HSI 64 MHz -> PLL1 (/4 x75 = 1200 MHz, or x100 = 1600 MHz with overdrive)
      IC1  /2  -> CPU                 600 MHz  (800 MHz overdrive)
      IC2  /3  -> AXI / system bus    400 MHz  (/4 with overdrive)
      IC6  /3  -> system clock C      400 MHz
      IC11 /3  -> system clock D      400 MHz
    HCLK = bus / 2 = 200 MHz, PCLK1/2/4/5 = HCLK

  The ROM bootloader may leave the CPU on a PLL, so everything is moved back to
  HSI before PLL1 is changed. If any step times out, the CPU stays on HSI and
  clocks_init() returns false.

  UNTESTED on hardware.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "n6_regs.h"

extern uint32_t SystemCoreClock;

namespace HALN6 {

static constexpr uint32_t HSI_HZ = 64000000U;

static constexpr uint32_t PLL_M = 4U;
#if HAL_N6_CPU_OVERDRIVE
static constexpr uint32_t PLL_N = 100U;     // 1600 MHz
static constexpr uint32_t IC_CPU_DIV = 2U;  // 800 MHz
static constexpr uint32_t IC_BUS_DIV = 4U;  // 400 MHz
#else
static constexpr uint32_t PLL_N = 75U;      // 1200 MHz
static constexpr uint32_t IC_CPU_DIV = 2U;  // 600 MHz
static constexpr uint32_t IC_BUS_DIV = 3U;  // 400 MHz
#endif
static constexpr uint32_t PLL_HZ = HSI_HZ / PLL_M * PLL_N;

// switch values in CFGR1
static constexpr uint32_t SW_HSI = 0U;
static constexpr uint32_t SW_IC = 3U;       // CPU: IC1, system bus: IC2/IC6/IC11

static uint32_t _cpu_hz = HSI_HZ;
static uint32_t _bus_hz = HSI_HZ;

static uint32_t hpre_shift()
{
    return (RCC->CFGR2 & RCC_CFGR2_HPRE_Msk) >> RCC_CFGR2_HPRE_Pos;
}

uint32_t cpu_hz()
{
    return _cpu_hz;
}

uint32_t hclk_hz()
{
    return _bus_hz >> hpre_shift();
}

uint32_t pclk2_hz()
{
    return hclk_hz() >> ((RCC->CFGR2 & RCC_CFGR2_PPRE2_Msk) >> RCC_CFGR2_PPRE2_Pos);
}

static bool switch_to(uint32_t cpu_sw, uint32_t sys_sw)
{
    set_field(RCC->CFGR1, RCC_CFGR1_SYSSW_Msk, RCC_CFGR1_SYSSW_Pos, sys_sw);
    if (!wait_bits(RCC->CFGR1, RCC_CFGR1_SYSSWS_Msk, sys_sw << RCC_CFGR1_SYSSWS_Pos)) {
        return false;
    }
    set_field(RCC->CFGR1, RCC_CFGR1_CPUSW_Msk, RCC_CFGR1_CPUSW_Pos, cpu_sw);
    return wait_bits(RCC->CFGR1, RCC_CFGR1_CPUSWS_Msk, cpu_sw << RCC_CFGR1_CPUSWS_Pos);
}

// ICx: source PLL1, divider div (1..256)
static void ic_config(volatile uint32_t &cfgr, uint32_t enable_bit, uint32_t div)
{
    RCC->DIVENCR = enable_bit;
    cfgr = ((div - 1U) << RCC_IC1CFGR_IC1INT_Pos) | (0U << RCC_IC1CFGR_IC1SEL_Pos);
    RCC->DIVENSR = enable_bit;
}

bool clocks_init()
{
    RCC->AHB4ENSR = RCC_AHB4ENSR_PWRENS_Msk;     // PWR registers (VOS, VDDIO)
    (void)RCC->AHB4ENR;
    // HSI on, undivided
    RCC->CSR = RCC_CSR_HSIONS_Msk;
    if (!wait_bits(RCC->SR, RCC_SR_HSIRDY_Msk, RCC_SR_HSIRDY_Msk)) {
        return false;
    }
    set_field(RCC->HSICFGR, RCC_HSICFGR_HSIDIV_Msk, RCC_HSICFGR_HSIDIV_Pos, 0U);

    // CPU and buses off any PLL the boot ROM may have used
    if (!switch_to(SW_HSI, SW_HSI)) {
        return false;
    }
    _cpu_hz = _bus_hz = HSI_HZ;
    SystemCoreClock = HSI_HZ;

#if HAL_N6_CPU_OVERDRIVE
    PWR->VOSCR |= PWR_VOSCR_VOS_Msk;
    if (!wait_bits(PWR->VOSCR, PWR_VOSCR_VOSRDY_Msk, PWR_VOSCR_VOSRDY_Msk)) {
        return false;
    }
#endif

    // PLL1: HSI / M * N, integer mode, no spread spectrum, P1 = P2 = 1
    RCC->CCR = RCC_CCR_PLL1ONC_Msk;
    if (!wait_bits(RCC->SR, RCC_SR_PLL1RDY_Msk, 0U)) {
        return false;
    }
    RCC->PLL1CFGR1 = (0U << RCC_PLL1CFGR1_PLL1SEL_Pos) |
                     (PLL_M << RCC_PLL1CFGR1_PLL1DIVM_Pos) |
                     (PLL_N << RCC_PLL1CFGR1_PLL1DIVN_Pos);          // BYP = 0
    RCC->PLL1CFGR2 = 0U;                                             // no fraction
    RCC->PLL1CFGR3 = (1U << RCC_PLL1CFGR3_PLL1PDIV1_Pos) |
                     (1U << RCC_PLL1CFGR3_PLL1PDIV2_Pos) |
                     RCC_PLL1CFGR3_PLL1MODSSDIS_Msk |
                     RCC_PLL1CFGR3_PLL1MODSSRST_Msk |
                     RCC_PLL1CFGR3_PLL1PDIVEN_Msk;
    RCC->CSR = RCC_CSR_PLL1ONS_Msk;
    if (!wait_bits(RCC->SR, RCC_SR_PLL1RDY_Msk, RCC_SR_PLL1RDY_Msk)) {
        return false;
    }

    ic_config(RCC->IC1CFGR, RCC_DIVENSR_IC1ENS_Msk, IC_CPU_DIV);
    ic_config(RCC->IC2CFGR, RCC_DIVENSR_IC2ENS_Msk, IC_BUS_DIV);
    ic_config(RCC->IC6CFGR, RCC_DIVENSR_IC6ENS_Msk, IC_BUS_DIV);
    ic_config(RCC->IC11CFGR, RCC_DIVENSR_IC11ENS_Msk, IC_BUS_DIV);

    // HCLK = bus / 2, APB = HCLK, timers = HCLK
    RCC->CFGR2 = (1U << RCC_CFGR2_HPRE_Pos);

    if (!switch_to(SW_IC, SW_IC)) {
        switch_to(SW_HSI, SW_HSI);
        return false;
    }
    _cpu_hz = PLL_HZ / IC_CPU_DIV;
    _bus_hz = PLL_HZ / IC_BUS_DIV;
    SystemCoreClock = _cpu_hz;
    return true;
}

} // namespace HALN6

#endif
