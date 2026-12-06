// SPDX-License-Identifier: GPL-3.0-or-later
/*
  STM32N6 clock tree, from HSI 64 MHz.

  nominal (HAL_N6_CPU_OVERDRIVE 0):
    PLL1 /4 x75 = 1200 MHz
      IC1  /2 -> CPU                       600 MHz
      IC2  /3 -> AXI bus                   400 MHz
      IC6  /3 -> NPU                       400 MHz
      IC11 /3 -> NPU RAMs (AXISRAM3..6)    400 MHz
  overdrive (HAL_N6_CPU_OVERDRIVE 1), as ST's STM32N6570-DK examples:
    board SMPS to overdrive voltage, VOS high
    PLL1 /2 x25 = 800 MHz:   IC1 /1 -> CPU 800 MHz, IC2 /2 -> AXI 400 MHz
    PLL2 /8 x125 = 1000 MHz: IC6 /1 -> NPU 1000 MHz
    PLL3 /8 x225 /2 = 900 MHz: IC11 /1 -> NPU RAMs 900 MHz
  both: HCLK = AXI / 2 = 200 MHz, PCLK1/2/4/5 = HCLK

  The ROM bootloader may leave the CPU on a PLL, so everything moves back to
  HSI before a PLL is changed. If a step times out, the CPU stays on HSI and
  clocks_init() returns false.

  UNTESTED on hardware.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "xspi.h"

extern uint32_t SystemCoreClock;

namespace HALN6 {

static constexpr uint32_t HSI_HZ = 64000000U;

struct Pll {
    uint8_t m, n, p1, p2;
    constexpr uint32_t hz() const { return HSI_HZ / m * n / p1 / p2; }
};

// IC source select values
static constexpr uint32_t IC_PLL1 = 0U, IC_PLL2 = 1U, IC_PLL3 = 2U;

#if HAL_N6_CPU_OVERDRIVE
static constexpr Pll PLL1 {2, 25, 1, 1};        // 800 MHz
static constexpr Pll PLL2 {8, 125, 1, 1};       // 1000 MHz
static constexpr Pll PLL3 {8, 225, 1, 2};       // 900 MHz
static constexpr uint32_t CPU_SRC = IC_PLL1, CPU_DIV = 1, CPU_HZ = PLL1.hz() / CPU_DIV;
static constexpr uint32_t BUS_SRC = IC_PLL1, BUS_DIV = 2, BUS_HZ = PLL1.hz() / BUS_DIV;
static constexpr uint32_t NPU_SRC = IC_PLL2, NPU_DIV = 1, NPU_HZ = PLL2.hz() / NPU_DIV;
static constexpr uint32_t NPURAM_SRC = IC_PLL3, NPURAM_DIV = 1, NPURAM_HZ = PLL3.hz() / NPURAM_DIV;
#else
static constexpr Pll PLL1 {4, 75, 1, 1};        // 1200 MHz
static constexpr uint32_t CPU_SRC = IC_PLL1, CPU_DIV = 2, CPU_HZ = PLL1.hz() / CPU_DIV;
static constexpr uint32_t BUS_SRC = IC_PLL1, BUS_DIV = 3, BUS_HZ = PLL1.hz() / BUS_DIV;
static constexpr uint32_t NPU_SRC = IC_PLL1, NPU_DIV = 3, NPU_HZ = PLL1.hz() / NPU_DIV;
static constexpr uint32_t NPURAM_SRC = IC_PLL1, NPURAM_DIV = 3, NPURAM_HZ = PLL1.hz() / NPURAM_DIV;
#endif

// switch values in CFGR1
static constexpr uint32_t SW_HSI = 0U;
static constexpr uint32_t SW_IC = 3U;       // CPU: IC1, system bus: IC2/IC6/IC11

static uint32_t _cpu_hz = HSI_HZ;
static uint32_t _bus_hz = HSI_HZ;
static uint32_t _npu_hz = HSI_HZ;

static bool _pll1_on;

uint32_t cpu_hz() { return _cpu_hz; }
uint32_t npu_hz() { return _npu_hz; }

uint32_t hclk_hz()
{
    return _bus_hz >> ((RCC->CFGR2 & RCC_CFGR2_HPRE_Msk) >> RCC_CFGR2_HPRE_Pos);
}

uint32_t pclk1_hz()
{
    return hclk_hz() >> ((RCC->CFGR2 & RCC_CFGR2_PPRE1_Msk) >> RCC_CFGR2_PPRE1_Pos);
}

uint32_t pclk5_hz()
{
    return hclk_hz() >> ((RCC->CFGR2 & RCC_CFGR2_PPRE5_Msk) >> RCC_CFGR2_PPRE5_Pos);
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

/*
  PLLx from HSI, integer mode, no spread spectrum. The PLL1..4 registers and
  the CSR/CCR/SR bits share one layout (PLLx bit = PLL1 bit << (x - 1)).
 */
static bool pll_start(uint32_t index, const Pll &p)
{
    volatile uint32_t *cfgr = &RCC->PLL1CFGR1 + 4U * index;     // 0x10 bytes per PLL
    const uint32_t on = RCC_CSR_PLL1ONS_Msk << index;
    const uint32_t rdy = RCC_SR_PLL1RDY_Msk << index;

    RCC->CCR = on;
    if (!wait_bits(RCC->SR, rdy, 0U)) {
        return false;
    }
    cfgr[0] = (0U << RCC_PLL1CFGR1_PLL1SEL_Pos) |
              (uint32_t(p.m) << RCC_PLL1CFGR1_PLL1DIVM_Pos) |
              (uint32_t(p.n) << RCC_PLL1CFGR1_PLL1DIVN_Pos);         // BYP = 0
    cfgr[1] = 0U;                                                    // no fraction
    cfgr[2] = (uint32_t(p.p1) << RCC_PLL1CFGR3_PLL1PDIV1_Pos) |
              (uint32_t(p.p2) << RCC_PLL1CFGR3_PLL1PDIV2_Pos) |
              RCC_PLL1CFGR3_PLL1MODSSDIS_Msk | RCC_PLL1CFGR3_PLL1MODSSRST_Msk |
              RCC_PLL1CFGR3_PLL1PDIVEN_Msk;
    RCC->CSR = on;
    return wait_bits(RCC->SR, rdy, rdy);
}

// ICx: source, divider (1..256)
static void ic_config(volatile uint32_t &cfgr, uint32_t enable_bit, uint32_t src, uint32_t div)
{
    RCC->DIVENCR = enable_bit;
    cfgr = ((div - 1U) << RCC_IC1CFGR_IC1INT_Pos) | (src << RCC_IC1CFGR_IC1SEL_Pos);
    RCC->DIVENSR = enable_bit;
}

#if HAL_N6_CPU_OVERDRIVE
static bool overdrive_supply()
{
    // board SMPS to its overdrive voltage, let it settle, then VOS high
    GPIO_TypeDef *port = HAL_N6_SMPS_PORT;
    const uint32_t index = (uint32_t(reinterpret_cast<uintptr_t>(port)) - GPIOA_BASE) / 0x400U;
    RCC->AHB4ENSR = 1UL << index;
    (void)RCC->AHB4ENR;
    port->BSRR = 1UL << HAL_N6_SMPS_PIN;
    set_field(port->MODER, 3UL << (HAL_N6_SMPS_PIN * 2U), HAL_N6_SMPS_PIN * 2U, 1U);   // output
    for (volatile uint32_t i = 0; i < 640000U; i++) {      // ~10 ms at 64 MHz
    }
    PWR->VOSCR |= PWR_VOSCR_VOS_Msk;
    return wait_bits(PWR->VOSCR, PWR_VOSCR_VOSRDY_Msk, PWR_VOSCR_VOSRDY_Msk);
}
#endif

bool clocks_init()
{
    RCC->AHB4ENSR = RCC_AHB4ENSR_PWRENS_Msk;     // PWR registers (VOS, VDDIO)
    (void)RCC->AHB4ENR;

#if HAL_N6_VCORE_EXTERNAL
    // VDDCORE comes from the board's SMPS: internal step-down off (it is on
    // at reset), as ST's own start-up code for this board does
    PWR->CR1 &= ~PWR_CR1_SDEN_Msk;
    if (!wait_bits(PWR->VOSCR, PWR_VOSCR_ACTVOSRDY_Msk, PWR_VOSCR_ACTVOSRDY_Msk)) {
        return false;
    }
#endif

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
    _cpu_hz = _bus_hz = _npu_hz = HSI_HZ;
    SystemCoreClock = HSI_HZ;

#if HAL_N6_CPU_OVERDRIVE
    if (!overdrive_supply() || !pll_start(0, PLL1) || !pll_start(1, PLL2) || !pll_start(2, PLL3)) {
        return false;
    }
#else
    if (!pll_start(0, PLL1)) {
        return false;
    }
#endif

    ic_config(RCC->IC1CFGR, RCC_DIVENSR_IC1ENS_Msk, CPU_SRC, CPU_DIV);
    ic_config(RCC->IC2CFGR, RCC_DIVENSR_IC2ENS_Msk, BUS_SRC, BUS_DIV);
    ic_config(RCC->IC6CFGR, RCC_DIVENSR_IC6ENS_Msk, NPU_SRC, NPU_DIV);
    ic_config(RCC->IC11CFGR, RCC_DIVENSR_IC11ENS_Msk, NPURAM_SRC, NPURAM_DIV);

    // HCLK = bus / 2, APB = HCLK, timers = HCLK
    RCC->CFGR2 = (1U << RCC_CFGR2_HPRE_Pos);

    if (!switch_to(SW_IC, SW_IC)) {
        switch_to(SW_HSI, SW_HSI);
        return false;
    }
    _cpu_hz = CPU_HZ;
    _bus_hz = BUS_HZ;
    _npu_hz = NPU_HZ;
    (void)NPURAM_HZ;
    SystemCoreClock = _cpu_hz;
    _pll1_on = true;
    return true;
}

uint32_t ic_clock_enable(uint32_t ic, uint32_t max_hz)
{
    if (!_pll1_on || ic < 1U || ic > 20U || max_hz == 0U) {
        return 0;
    }
    const uint32_t div = MIN_U32(MAX_U32((PLL1.hz() + max_hz - 1U) / max_hz, 1U), 256U);
    volatile uint32_t *cfgr = &RCC->IC1CFGR + (ic - 1U);
    ic_config(*cfgr, 1UL << (RCC_DIVENSR_IC1ENS_Pos + ic - 1U), IC_PLL1, div);
    return PLL1.hz() / div;
}

} // namespace HALN6

#endif
