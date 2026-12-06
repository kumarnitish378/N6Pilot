// SPDX-License-Identifier: GPL-3.0-or-later
/*
  LTDC driver for the board's RGB panel. UNTESTED on hardware.

  Pixel clock: IC16 from PLL1, at most HAL_N6_LCD_PCLK_HZ (LTDCSEL = IC16).
  Layer 1 only, RGB565, opaque, full screen. Frame changes are latched at the
  vertical blank by the layer's own reload (LxRCR.VBR), so there is no tearing.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6 && HAL_N6_LCD_ENABLED

#include "lcd.h"
#include "n6_regs.h"

namespace HALN6 {

struct Pin {
    GPIO_TypeDef *port;
    uint32_t pin;
};
static const Pin lcd_pins[] = { HAL_N6_LCD_PINS };
static const Pin ctrl_pins[] = { HAL_N6_LCD_CTRL_PINS };

static constexpr uint32_t RIF_MASTER_LTDC1 = 10;
static constexpr uint32_t PF_RGB565 = 4;            // N6 LTDC pixel format code
static constexpr uint32_t LTDCSEL_IC16 = 2;

static constexpr uint32_t W = HAL_N6_LCD_WIDTH, H = HAL_N6_LCD_HEIGHT;
static constexpr uint32_t AHBP = HAL_N6_LCD_HSYNC + HAL_N6_LCD_HBP - 1U;   // accumulated
static constexpr uint32_t AVBP = HAL_N6_LCD_VSYNC + HAL_N6_LCD_VBP - 1U;

uint16_t lcd_width() { return uint16_t(W); }
uint16_t lcd_height() { return uint16_t(H); }

bool lcd_init(const void *fb)
{
    const uint32_t pclk = ic_clock_enable(16, HAL_N6_LCD_PCLK_HZ);
    if (pclk == 0) {
        return false;                   // no PLL: no pixel clock
    }
    set_field(RCC->CCIPR4, RCC_CCIPR4_LTDCSEL_Msk, RCC_CCIPR4_LTDCSEL_Pos, LTDCSEL_IC16);
    RCC->APB5ENSR = RCC_APB5ENSR_LTDCENS_Msk;
    (void)RCC->APB5ENR;
    RCC->APB5RSTSR = RCC_APB5RSTSR_LTDCRSTS_Msk;
    RCC->APB5RSTCR = RCC_APB5RSTCR_LTDCRSTC_Msk;
    rif_master_secure(RIF_MASTER_LTDC1);
    rif_slave_secure(3, 6);             // LTDC
    rif_slave_secure(3, 7);             // LTDC layer 1
    rif_slave_secure(3, 8);             // LTDC layer 2

    for (const Pin &p : lcd_pins) {
        gpio_set_af(p.port, p.pin, HAL_N6_LCD_AF, GpioSpeed::HIGH);
    }
    for (const Pin &p : ctrl_pins) {
        gpio_set_output(p.port, p.pin, false);
    }

    // timings (sync pulses and porches in pixel clocks), all signals active low
    LTDC->SSCR = ((HAL_N6_LCD_HSYNC - 1U) << LTDC_SSCR_HSW_Pos) | (HAL_N6_LCD_VSYNC - 1U);
    LTDC->BPCR = (AHBP << LTDC_BPCR_AHBP_Pos) | AVBP;
    LTDC->AWCR = ((AHBP + W) << LTDC_AWCR_AAW_Pos) | (AVBP + H);
    LTDC->TWCR = ((AHBP + W + HAL_N6_LCD_HFP) << LTDC_TWCR_TOTALW_Pos) | (AVBP + H + HAL_N6_LCD_VFP);
    LTDC->GCR = 0;
    LTDC->BCCR = 0;                     // black outside the layer

    LTDC_Layer_TypeDef *l = LTDC_Layer1;
    l->WHPCR = ((AHBP + W) << LTDC_LxWHPCR_WHSPPOS_Pos) | (AHBP + 1U);
    l->WVPCR = ((AVBP + H) << LTDC_LxWVPCR_WVSPPOS_Pos) | (AVBP + 1U);
    l->PFCR = PF_RGB565;
    l->CACR = 255U;                     // opaque
    l->DCCR = 0;
    l->BFCR = (4U << LTDC_LxBFCR_BF1_Pos) | (5U << LTDC_LxBFCR_BF2_Pos);   // constant alpha
    l->CFBAR = uint32_t(uintptr_t(fb));
    l->CFBLR = ((W * 2U) << LTDC_LxCFBLR_CFBP_Pos) | (W * 2U + 7U);
    l->CFBLNR = H;
    l->CR = LTDC_LxCR_LEN;
    l->RCR = LTDC_LxRCR_IMR | LTDC_LxRCR_GRMSK;

    LTDC->GCR = LTDC_GCR_LTDCEN;

    // panel out of reset, enabled, backlight last
    for (const Pin &p : ctrl_pins) {
        gpio_write(p.port, p.pin, true);
        spin_us(2000);
    }
    return true;
}

void lcd_show(const void *fb)
{
    LTDC_Layer1->CFBAR = uint32_t(uintptr_t(fb));
    LTDC_Layer1->RCR = LTDC_LxRCR_VBR | LTDC_LxRCR_GRMSK;
}

bool lcd_show_done()
{
    return (LTDC_Layer1->RCR & LTDC_LxRCR_VBR) == 0;
}

} // namespace HALN6

#endif
