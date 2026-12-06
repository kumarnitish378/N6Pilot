// SPDX-License-Identifier: GPL-3.0-or-later
/*
  FDCAN1 (Bosch M_CAN) for DroneCAN. UNTESTED on hardware.

  Message RAM (SRAMCAN, 32-bit words), elements sized for 64-byte payloads:
    RX FIFO 0: 32 x 72 bytes at offset 0
    TX FIFO  : 16 x 72 bytes after it
  No filters: every frame goes to RX FIFO 0 (GFC accept-non-matching).
  The RX-new-message interrupt (line 0) copies frames into a software ring
  and wakes receive(). Classic CAN and CAN FD frames; FD bit-rate switching
  is not used (one bit rate).

  The STM32N6570-DK has no CAN transceiver: FDCAN1 RX PD0, TX PH2 (AF6)
  need an external one (e.g. on the Arduino connector).
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6 && HAL_N6_CAN_ENABLED

#include "n6_regs.h"
#include <string.h>

using namespace HALN6;

static constexpr uint32_t ELEM_WORDS = 18;          // 2 header + 16 data words
static constexpr uint32_t RX_ELEMS = 32;
static constexpr uint32_t TX_ELEMS = 16;
static constexpr uint32_t RX_OFFSET = 0;
static constexpr uint32_t TX_OFFSET = RX_OFFSET + RX_ELEMS * ELEM_WORDS * 4U;
static constexpr uint32_t DATA_64 = 7;              // element data field size code: 64 bytes
static constexpr uint32_t IRQ_PRIO = 6;

static volatile uint32_t *ram_word(uint32_t byte_offset)
{
    return reinterpret_cast<volatile uint32_t *>(SRAMCAN_BASE + byte_offset);
}

static const uint8_t dlc_to_len[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64};

static uint8_t len_to_dlc(uint8_t len)
{
    for (uint8_t d = 0; d < 16; d++) {
        if (dlc_to_len[d] >= len) {
            return d;
        }
    }
    return 15;
}

// nominal bit timing: tq count 8..25, sample point near 87.5 %
static bool bit_timing(uint32_t clk, uint32_t bitrate, uint32_t &nbtp)
{
    for (uint32_t tq = 25; tq >= 8; tq--) {
        if (clk % (bitrate * tq) != 0) {
            continue;
        }
        const uint32_t brp = clk / (bitrate * tq);
        if (brp < 1 || brp > 512) {
            continue;
        }
        const uint32_t seg2 = MAX_U32(tq / 8U, 2U);
        const uint32_t seg1 = tq - 1U - seg2;
        nbtp = ((seg2 - 1U) << FDCAN_NBTP_NSJW_Pos) | ((brp - 1U) << FDCAN_NBTP_NBRP_Pos) |
               ((seg1 - 1U) << FDCAN_NBTP_NTSEG1_Pos) | ((seg2 - 1U) << FDCAN_NBTP_NTSEG2_Pos);
        return true;
    }
    return false;
}

bool CANIface::init(uint32_t bitrate)
{
    if (_open) {
        return true;
    }
    RCC->APB1ENSR2 = RCC_APB1ENSR2_FDCANENS_Msk;
    (void)RCC->APB1ENR2;
    // FDCANSEL reset value: PCLK1
    gpio_set_af(HAL_N6_CAN_RX_PORT, HAL_N6_CAN_RX_PIN, HAL_N6_CAN_AF, GpioSpeed::MEDIUM, true);
    gpio_set_af(HAL_N6_CAN_TX_PORT, HAL_N6_CAN_TX_PIN, HAL_N6_CAN_AF, GpioSpeed::MEDIUM);

    uint32_t nbtp;
    if (!bit_timing(pclk1_hz(), bitrate, nbtp)) {
        return false;
    }

    FDCAN_GlobalTypeDef *c = FDCAN1;
    c->CCCR |= FDCAN_CCCR_INIT;
    if (!wait_bits(c->CCCR, FDCAN_CCCR_INIT, FDCAN_CCCR_INIT)) {
        return false;
    }
    c->CCCR |= FDCAN_CCCR_CCE;
    c->CCCR |= FDCAN_CCCR_FDOE;                 // accept and send FD frames, no bit-rate switch
    c->NBTP = nbtp;

    // message RAM layout
    for (uint32_t w = 0; w < (TX_OFFSET + TX_ELEMS * ELEM_WORDS * 4U) / 4U; w++) {
        *ram_word(w * 4U) = 0;
    }
    c->SIDFC = 0;
    c->XIDFC = 0;
    c->GFC = 0;                                 // non-matching frames -> RX FIFO 0
    c->RXF0C = (RX_ELEMS << FDCAN_RXF0C_F0S_Pos) | RX_OFFSET;
    c->RXESC = DATA_64 << FDCAN_RXESC_F0DS_Pos;
    c->TXBC = (TX_ELEMS << FDCAN_TXBC_TFQS_Pos) | TX_OFFSET;      // FIFO mode, no dedicated buffers
    c->TXESC = DATA_64 << FDCAN_TXESC_TBDS_Pos;

    c->IR = 0xFFFFFFFFU;
    c->IE = FDCAN_IE_RF0NE;
    c->ILS = 0;                                 // all on line 0
    c->ILE = FDCAN_ILE_EINT0;
    irq_attach(FDCAN1_IT0_IRQn, irq, this, IRQ_PRIO);

    c->CCCR &= ~FDCAN_CCCR_INIT;
    _open = true;
    return true;
}

void CANIface::irq(void *arg)
{
    CANIface *self = static_cast<CANIface *>(arg);
    FDCAN_GlobalTypeDef *c = FDCAN1;
    c->IR = FDCAN_IR_RF0N;
    bool got = false;
    while ((c->RXF0S & FDCAN_RXF0S_F0FL_Msk) != 0) {
        const uint32_t gi = (c->RXF0S & FDCAN_RXF0S_F0GI_Msk) >> FDCAN_RXF0S_F0GI_Pos;
        const uint32_t base = RX_OFFSET + gi * ELEM_WORDS * 4U;
        const uint32_t r0 = *ram_word(base);
        const uint32_t r1 = *ram_word(base + 4U);
        const uint32_t next = (self->_rx_head + 1U) % RX_RING;
        if (next != self->_rx_tail) {
            NP_HAL_CANFrame &f = self->_rx[self->_rx_head];
            const bool xtd = (r0 & (1UL << 30)) != 0;
            f.id = xtd ? (r0 & 0x1FFFFFFFU) : ((r0 >> 18) & 0x7FFU);
            f.dlc = dlc_to_len[(r1 >> 16) & 0xFU];
            f.canfd = (r1 & (1UL << 21)) != 0;
            for (uint32_t w = 0; w < (f.dlc + 3U) / 4U; w++) {
                const uint32_t v = *ram_word(base + 8U + w * 4U);
                memcpy(&f.data[w * 4U], &v, 4);
            }
            self->_rx_head = next;
            got = true;
        } else {
            self->_rx_overflow++;
        }
        c->RXF0A = gi;
    }
    if (got) {
        self->_rx_event.signal_ISR();
    }
}

bool CANIface::send(const NP_HAL_CANFrame &frame)
{
    if (!_open || frame.dlc > 64) {
        return false;
    }
    WITH_SEMAPHORE(_tx_sem);
    FDCAN_GlobalTypeDef *c = FDCAN1;
    if (c->TXFQS & FDCAN_TXFQS_TFQF) {
        return false;                           // TX FIFO full
    }
    const uint32_t pi = (c->TXFQS & FDCAN_TXFQS_TFQPI_Msk) >> FDCAN_TXFQS_TFQPI_Pos;
    const uint32_t base = TX_OFFSET + pi * ELEM_WORDS * 4U;
    const uint8_t dlc = len_to_dlc(frame.dlc);
    *ram_word(base) = (1UL << 30) | (frame.id & 0x1FFFFFFFU);      // extended id
    *ram_word(base + 4U) = (uint32_t(dlc) << 16) | (frame.canfd ? (1UL << 21) : 0U);
    uint8_t padded[64] {};
    memcpy(padded, frame.data, frame.dlc);
    for (uint32_t w = 0; w < (dlc_to_len[dlc] + 3U) / 4U; w++) {
        uint32_t v;
        memcpy(&v, &padded[w * 4U], 4);
        *ram_word(base + 8U + w * 4U) = v;
    }
    __DSB();
    c->TXBAR = 1UL << pi;
    return true;
}

bool CANIface::receive(NP_HAL_CANFrame &frame, uint32_t timeout_us)
{
    if (!_open) {
        return false;
    }
    for (;;) {
        {
            const uint32_t primask = __get_PRIMASK();
            __disable_irq();
            const bool have = _rx_tail != _rx_head;
            if (have) {
                frame = _rx[_rx_tail];
                _rx_tail = (_rx_tail + 1U) % RX_RING;
            }
            __set_PRIMASK(primask);
            if (have) {
                return true;
            }
        }
        if (timeout_us == 0 || !_rx_event.wait((timeout_us + 999U) / 1000U)) {
            return false;
        }
        timeout_us = 0;             // one wait only
    }
}

#endif
