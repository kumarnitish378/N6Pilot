// SPDX-License-Identifier: GPL-3.0-or-later
/*
  ETH1 (Synopsys Ethernet QoS MAC) in RGMII mode with the board's Realtek
  RTL8211F PHY at MDIO address 1 (STM32N6570-DK). UNTESTED on hardware.

  DMA: one RX and one TX ring of 16-byte descriptors, buffers 1536 bytes,
  all in the non-cacheable .nocache section (MPU region set up by
  system_init), so no cache maintenance is needed around the DMA. The MAC
  is a secure bus master (RIF), like the NPU.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6 && HAL_N6_ETH_ENABLED

#include "n6_regs.h"
#include "eth.h"
#include <string.h>

namespace HALN6 {

static constexpr uint32_t RX_N = 12;
static constexpr uint32_t TX_N = 8;
static constexpr uint32_t BUF_SIZE = 1536;
static constexpr uint32_t PHY = HAL_N6_ETH_PHY_ADDR;
static constexpr uint32_t IRQ_PRIO = 6;

struct Desc {
    volatile uint32_t des0, des1, des2, des3;
};
static constexpr uint32_t OWN = 1UL << 31;
static constexpr uint32_t RX_IOC = 1UL << 30;
static constexpr uint32_t RX_BUF1V = 1UL << 24;
static constexpr uint32_t RX_FD = 1UL << 29;
static constexpr uint32_t RX_LD = 1UL << 28;
static constexpr uint32_t RX_ES = 1UL << 15;
static constexpr uint32_t TX_IOC = 1UL << 31;
static constexpr uint32_t TX_FD = 1UL << 29;
static constexpr uint32_t TX_LD = 1UL << 28;

HAL_NOCACHE_SECTION alignas(32) static Desc rx_desc[RX_N];
HAL_NOCACHE_SECTION alignas(32) static Desc tx_desc[TX_N];
HAL_NOCACHE_SECTION alignas(32) static uint8_t rx_buf[RX_N][BUF_SIZE];
HAL_NOCACHE_SECTION alignas(32) static uint8_t tx_buf[TX_N][BUF_SIZE];

static uint32_t rx_next;        // next descriptor to look at
static uint32_t tx_head;        // next free
static uint32_t tx_tail;        // oldest in flight
static uint32_t link_mbps;
static void (*irq_callback)(void *);
static void *irq_arg;

static uint32_t addr(const volatile void *p)
{
    return uint32_t(reinterpret_cast<uintptr_t>(p));
}

// ---- MDIO ----
static bool mdio_wait()
{
    return wait_bits(ETH1->MACMDIOAR, ETH_MACMDIOAR_GB, 0, 200000U);
}

static uint32_t mdio_cr()
{
    const uint32_t mhz = hclk_hz() / 1000000U;      // CSR clock
    if (mhz < 35) return 2;
    if (mhz < 60) return 3;
    if (mhz < 100) return 0;
    if (mhz < 150) return 1;
    if (mhz < 250) return 4;
    return 5;
}

static bool mdio_read(uint32_t reg, uint16_t &val)
{
    if (!mdio_wait()) {
        return false;
    }
    ETH1->MACMDIOAR = (PHY << ETH_MACMDIOAR_PA_Pos) | (reg << ETH_MACMDIOAR_RDA_Pos) |
                      (mdio_cr() << ETH_MACMDIOAR_CR_Pos) | (3U << ETH_MACMDIOAR_GOC_Pos) | ETH_MACMDIOAR_GB;
    if (!mdio_wait()) {
        return false;
    }
    val = uint16_t(ETH1->MACMDIODR & 0xFFFFU);
    return true;
}

static bool mdio_write(uint32_t reg, uint16_t val)
{
    if (!mdio_wait()) {
        return false;
    }
    ETH1->MACMDIODR = val;
    ETH1->MACMDIOAR = (PHY << ETH_MACMDIOAR_PA_Pos) | (reg << ETH_MACMDIOAR_RDA_Pos) |
                      (mdio_cr() << ETH_MACMDIOAR_CR_Pos) | (1U << ETH_MACMDIOAR_GOC_Pos) | ETH_MACMDIOAR_GB;
    return mdio_wait();
}

// ---- interrupt ----
static void eth_irq(void *)
{
    const uint32_t sr = ETH1->DMA_CH[0].DMACSR;
    ETH1->DMA_CH[0].DMACSR = sr;          // write 1 to clear
    if (irq_callback != nullptr) {
        irq_callback(irq_arg);
    }
}

// ---- init ----
static void rx_give(uint32_t i)
{
    Desc &d = rx_desc[i];
    d.des0 = addr(rx_buf[i]);
    d.des1 = 0;
    d.des2 = 0;
    __DMB();
    d.des3 = OWN | RX_IOC | RX_BUF1V;
}

bool eth_init(const uint8_t mac[6], void (*cb)(void *), void *arg)
{
    irq_callback = cb;
    irq_arg = arg;

    // secure bus master + secure registers (RIF master 6, RISC 1/28)
    rif_master_secure(6U);
    rif_slave_secure(1U, 28U);

    // RGMII, kernel clock HCLK; clocks on; reset
    set_field(RCC->CCIPR2, RCC_CCIPR2_ETH1SEL_Msk, RCC_CCIPR2_ETH1SEL_Pos, 1U);
    set_field(RCC->CCIPR2, RCC_CCIPR2_ETH1CLKSEL_Msk, RCC_CCIPR2_ETH1CLKSEL_Pos, 0U);
    RCC->AHB5ENSR = RCC_AHB5ENSR_ETH1ENS_Msk | RCC_AHB5ENSR_ETH1MACENS_Msk |
                    RCC_AHB5ENSR_ETH1TXENS_Msk | RCC_AHB5ENSR_ETH1RXENS_Msk;
    (void)RCC->AHB5ENR;
    RCC->AHB5RSTSR = RCC_AHB5RSTSR_ETH1RSTS_Msk;
    (void)RCC->AHB5RSTR;
    RCC->AHB5RSTCR = RCC_AHB5RSTCR_ETH1RSTC_Msk;

    // pins as ST's STM32N6570-DK Ethernet example: MDC PD1, MDIO PD12, PHY
    // interrupt PD3, ETH1_CLK PF5, CLK125 PF2, RGMII data/control on PF/PG
    // (pulled up), GTX_CLK PF0 (AF12)
    static const struct { GPIO_TypeDef *port; uint8_t pin; uint8_t af; bool pull_up; GpioSpeed speed; } pins[] = {
        {GPIOD, 1, 11, false, GpioSpeed::VERY_HIGH}, {GPIOD, 12, 11, false, GpioSpeed::VERY_HIGH},
        {GPIOD, 3, 11, false, GpioSpeed::VERY_HIGH},
        {GPIOF, 2, 11, true, GpioSpeed::VERY_HIGH}, {GPIOF, 5, 11, true, GpioSpeed::VERY_HIGH},
        {GPIOF, 7, 11, true, GpioSpeed::VERY_HIGH}, {GPIOF, 8, 11, true, GpioSpeed::VERY_HIGH},
        {GPIOF, 9, 11, true, GpioSpeed::VERY_HIGH}, {GPIOF, 10, 11, true, GpioSpeed::VERY_HIGH},
        {GPIOF, 11, 11, true, GpioSpeed::VERY_HIGH}, {GPIOF, 12, 11, true, GpioSpeed::VERY_HIGH},
        {GPIOF, 13, 11, true, GpioSpeed::VERY_HIGH}, {GPIOF, 14, 11, true, GpioSpeed::VERY_HIGH},
        {GPIOF, 15, 11, true, GpioSpeed::VERY_HIGH},
        {GPIOG, 3, 11, true, GpioSpeed::VERY_HIGH}, {GPIOG, 4, 11, true, GpioSpeed::VERY_HIGH},
        {GPIOF, 0, 12, true, GpioSpeed::MEDIUM},
    };
    for (const auto &p : pins) {
        gpio_set_af(p.port, p.pin, p.af, p.speed, p.pull_up);
    }

    // MAC software reset: completes only with the PHY's clocks running
    ETH1->DMAMR |= ETH_DMAMR_SWR;
    if (!wait_bits(ETH1->DMAMR, ETH_DMAMR_SWR, 0, 5000000U)) {
        return false;
    }

    // PHY: reset, then auto-negotiation (10/100/1000)
    if (!mdio_write(0, 0x8000U)) {
        return false;
    }
    for (uint32_t i = 0; i < 1000; i++) {
        uint16_t bmcr;
        if (mdio_read(0, bmcr) && (bmcr & 0x8000U) == 0) {
            break;
        }
        spin_us(1000);
    }
    mdio_write(0, 0x1200U);         // AN enable + restart

    // MAC address, filter (multicast for IGMP), MTL store-and-forward, RX queue 0 on
    ETH1->MACA0HR = ETH_MACA0HR_AE | (uint32_t(mac[5]) << 8) | mac[4];
    ETH1->MACA0LR = (uint32_t(mac[3]) << 24) | (uint32_t(mac[2]) << 16) | (uint32_t(mac[1]) << 8) | mac[0];
    ETH1->MACPFR = ETH_MACPFR_PM;
    ETH1->MTL_QUEUE[0].MTLTXQOMR = ETH_MTLTXQxOMR_TSF | (2U << ETH_MTLTXQxOMR_TXQEN_Pos);
    ETH1->MTL_QUEUE[0].MTLRXQOMR = ETH_MTLRXQxOMR_RSF;
    ETH1->MACRXQC0R = 2U << ETH_MACRXQC0R_RXQ0EN_Pos;

    // DMA rings
    ETH1->DMASBMR = ETH_DMASBMR_AAL;
    ETH1->DMA_CH[0].DMACCR = 0;                                   // descriptors back to back
    ETH1->DMA_CH[0].DMACTXCR = 32U << ETH_DMACxTXCR_TXPBL_Pos;
    ETH1->DMA_CH[0].DMACRXCR = (32U << ETH_DMACxRXCR_RXPBL_Pos) | (BUF_SIZE << ETH_DMACxRXCR_RBSZ_Pos);
    memset(tx_desc, 0, sizeof(tx_desc));
    for (uint32_t i = 0; i < RX_N; i++) {
        rx_give(i);
    }
    rx_next = tx_head = tx_tail = 0;
    ETH1->DMA_CH[0].DMACTXDLAR = addr(tx_desc);
    ETH1->DMA_CH[0].DMACTXRLR = TX_N - 1U;
    ETH1->DMA_CH[0].DMACTXDTPR = addr(tx_desc);
    ETH1->DMA_CH[0].DMACRXDLAR = addr(rx_desc);
    ETH1->DMA_CH[0].DMACRXRLR = RX_N - 1U;
    ETH1->DMA_CH[0].DMACRXDTPR = addr(&rx_desc[RX_N - 1U]);
    ETH1->DMA_CH[0].DMACSR = 0xFFFFFFFFU;
    ETH1->DMA_CH[0].DMACIER = ETH_DMACxIER_NIE | ETH_DMACxIER_RIE | ETH_DMACxIER_TIE |
                    ETH_DMACxIER_AIE | ETH_DMACxIER_FBEE | ETH_DMACxIER_RBUE;
    irq_attach(ETH1_IRQn, eth_irq, nullptr, IRQ_PRIO);
    ETH1->DMA_CH[0].DMACTXCR |= ETH_DMACxTXCR_ST;
    ETH1->DMA_CH[0].DMACRXCR |= ETH_DMACxRXCR_SR;
    return true;
}

bool eth_link_update(bool &up, uint32_t &mbps)
{
    uint16_t bmsr;
    if (!mdio_read(1, bmsr) || !mdio_read(1, bmsr)) {   // link bit latches low: read twice
        return false;
    }
    up = (bmsr & 0x0004U) != 0 && (bmsr & 0x0020U) != 0;
    if (!up) {
        if (link_mbps != 0) {
            ETH1->MACCR &= ~(ETH_MACCR_TE | ETH_MACCR_RE);
            link_mbps = 0;
        }
        mbps = 0;
        return true;
    }
    if (link_mbps == 0) {
        // RTL8211F PHYSR (page 0xA43, register 0x1A): speed bits 5:4, duplex bit 3
        uint16_t physr = 0;
        mdio_write(0x1F, 0x0A43U);
        mdio_read(0x1A, physr);
        mdio_write(0x1F, 0);
        const uint32_t speed = (physr >> 4) & 3U;
        link_mbps = speed == 2 ? 1000U : speed == 1 ? 100U : 10U;
        uint32_t cr = ETH_MACCR_ACS | ETH_MACCR_CST | ETH_MACCR_TE | ETH_MACCR_RE;
        if (physr & 0x0008U) {
            cr |= ETH_MACCR_DM;
        }
        if (link_mbps == 100U) {
            cr |= ETH_MACCR_PS | ETH_MACCR_FES;
        } else if (link_mbps == 10U) {
            cr |= ETH_MACCR_PS;
        }
        ETH1->MACCR = cr;
    }
    mbps = link_mbps;
    return true;
}

// ---- receive ----
uint32_t eth_rx_peek(const uint8_t **frame)
{
    for (;;) {
        Desc &d = rx_desc[rx_next];
        const uint32_t des3 = d.des3;
        if (des3 & OWN) {
            return 0;
        }
        const uint32_t len = des3 & 0x7FFFU;
        if ((des3 & (RX_FD | RX_LD)) == (RX_FD | RX_LD) && (des3 & RX_ES) == 0 && len > 0) {
            *frame = rx_buf[rx_next];
            return len;
        }
        eth_rx_release();       // error or a frame split over buffers (not expected): drop
    }
}

void eth_rx_release()
{
    rx_give(rx_next);
    __DSB();
    ETH1->DMA_CH[0].DMACRXDTPR = addr(&rx_desc[rx_next]);
    rx_next = (rx_next + 1U) % RX_N;
}

// ---- transmit ----
bool eth_tx(const uint8_t *const *parts, const uint16_t *lens, uint8_t nparts)
{
    // reclaim sent descriptors
    while (tx_tail != tx_head && (tx_desc[tx_tail].des3 & OWN) == 0) {
        tx_tail = (tx_tail + 1U) % TX_N;
    }
    const uint32_t next = (tx_head + 1U) % TX_N;
    if (next == tx_tail) {
        return false;
    }
    uint32_t len = 0;
    for (uint8_t i = 0; i < nparts; i++) {
        if (len + lens[i] > BUF_SIZE) {
            return false;
        }
        memcpy(&tx_buf[tx_head][len], parts[i], lens[i]);
        len += lens[i];
    }
    Desc &d = tx_desc[tx_head];
    d.des0 = addr(tx_buf[tx_head]);
    d.des1 = 0;
    d.des2 = TX_IOC | len;
    __DMB();
    d.des3 = OWN | TX_FD | TX_LD | len;
    __DSB();
    tx_head = next;
    ETH1->DMA_CH[0].DMACTXDTPR = addr(&tx_desc[tx_head]);
    return true;
}

} // namespace HALN6

#endif
