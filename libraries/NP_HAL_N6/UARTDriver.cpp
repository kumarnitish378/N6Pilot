// SPDX-License-Identifier: GPL-3.0-or-later
/*
  USART driver with GPDMA1 on both directions. UNTESTED on hardware.

  RX: one DMA block over a 2 KiB ring, restarted forever by a one-item
      linked list; the write position is RX_SIZE - BNDT. The USART idle-line
      interrupt and the DMA half / full interrupts wake wait_data().
  TX: threads copy into a 4 KiB ring; the DMA sends the oldest contiguous
      piece and its completion interrupt starts the next.
  Buffers are cache-line aligned: TX lines are cleaned before the DMA reads
  them, RX lines invalidated before the CPU reads them.
 */
#include "UARTDriver.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include <string.h>

namespace HALN6 {

static constexpr uint32_t DMA_ERRORS = DMA_CCR_DTEIE_Msk | DMA_CCR_ULEIE_Msk | DMA_CCR_USEIE_Msk;
static constexpr uint32_t DMA_MEM_PORT = 1;         // memory on port 1, peripheral on port 0
static constexpr uint32_t IRQ_PRIO = 6;             // uses FreeRTOS (>= 5)

bool UARTDriver::begin(uint32_t baud)
{
    if (_open) {
        _cfg.uart->CR1 &= ~USART_CR1_UE;
        _cfg.uart->BRR = (_cfg.kernel_hz() + baud / 2U) / baud;
        _cfg.uart->CR1 |= USART_CR1_UE;
        return true;
    }
    IRQn_Type rx_irq, tx_irq;
    _rx_dma = dma_alloc(rx_irq);
    _tx_dma = dma_alloc(tx_irq);
    if (_rx_dma == nullptr || _tx_dma == nullptr) {
        return false;
    }

    *_cfg.clk_enr = _cfg.clk_bit;
    (void)*_cfg.clk_enr;
    gpio_set_af(_cfg.tx_port, _cfg.tx_pin, _cfg.af, GpioSpeed::MEDIUM);
    gpio_set_af(_cfg.rx_port, _cfg.rx_pin, _cfg.af, GpioSpeed::MEDIUM, true);

    USART_TypeDef *u = _cfg.uart;
    u->CR1 = 0;
    u->CR2 = 0;
    u->CR3 = USART_CR3_DMAT | USART_CR3_DMAR | USART_CR3_OVRDIS;
    u->PRESC = 0;
    u->BRR = (_cfg.kernel_hz() + baud / 2U) / baud;     // 16x oversampling
    u->ICR = 0xFFFFFFFFU;

    // RX: peripheral -> ring, restarted by the linked-list item
    const uint32_t node = uint32_t(reinterpret_cast<uintptr_t>(&_rx_node));
    const uint32_t cllr = DMA_CLLR_UB1_Msk | DMA_CLLR_UDA_Msk | DMA_CLLR_ULL_Msk | (node & DMA_CLLR_LA_Msk);
    _rx_node.cbr1 = RX_SIZE;
    _rx_node.cdar = uint32_t(reinterpret_cast<uintptr_t>(_rx_buf));
    _rx_node.cllr = cllr;
    dcache_clean(&_rx_node, sizeof(_rx_node));
    dcache_invalidate(_rx_buf, RX_SIZE);

    DMA_Channel_TypeDef *r = _rx_dma;
    r->CLBAR = node & DMA_CLBAR_LBA_Msk;
    r->CTR1 = DMA_CTR1_DINC | (DMA_MEM_PORT << DMA_CTR1_DAP_Pos) | DMA_CTR1_SSEC | DMA_CTR1_DSEC;
    r->CTR2 = _cfg.req_rx;
    r->CBR1 = RX_SIZE;
    r->CSAR = uint32_t(reinterpret_cast<uintptr_t>(&u->RDR));
    r->CDAR = _rx_node.cdar;
    r->CLLR = cllr;
    r->CCR = DMA_CCR_HTIE_Msk | DMA_CCR_TCIE_Msk | DMA_ERRORS | (DMA_MEM_PORT << DMA_CCR_LAP_Pos);
    irq_attach(rx_irq, rx_dma_irq, this, IRQ_PRIO);
    r->CCR |= DMA_CCR_EN_Msk;

    // TX: set up per block in tx_kick()
    _tx_dma->CTR1 = DMA_CTR1_SINC | (DMA_MEM_PORT << DMA_CTR1_SAP_Pos) | DMA_CTR1_SSEC | DMA_CTR1_DSEC;
    _tx_dma->CTR2 = _cfg.req_tx | DMA_CTR2_DREQ;
    _tx_dma->CDAR = uint32_t(reinterpret_cast<uintptr_t>(&u->TDR));
    _tx_dma->CLLR = 0;
    irq_attach(tx_irq, tx_dma_irq, this, IRQ_PRIO);

    u->CR1 = USART_CR1_FIFOEN | USART_CR1_IDLEIE | USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
    irq_attach(_cfg.irq, uart_irq, this, IRQ_PRIO);
    _open = true;
    return true;
}

// ---- receive ----
uint32_t UARTDriver::rx_head() const
{
    const uint32_t left = (_rx_dma->CBR1 & DMA_CBR1_BNDT_Msk) >> DMA_CBR1_BNDT_Pos;
    return (RX_SIZE - left) & (RX_SIZE - 1U);
}

uint32_t UARTDriver::available()
{
    if (!_open) {
        return 0;
    }
    return (rx_head() - _rx_tail) & (RX_SIZE - 1U);
}

uint32_t UARTDriver::read(uint8_t *buf, uint32_t len)
{
    const uint32_t n = MIN_U32(available(), len);
    for (uint32_t done = 0; done < n;) {
        const uint32_t chunk = MIN_U32(n - done, RX_SIZE - _rx_tail);
        dcache_invalidate(&_rx_buf[_rx_tail], chunk);
        memcpy(buf + done, &_rx_buf[_rx_tail], chunk);
        _rx_tail = (_rx_tail + chunk) & (RX_SIZE - 1U);
        done += chunk;
    }
    _rx_bytes += n;
    return n;
}

bool UARTDriver::wait_data(uint32_t timeout_ms)
{
    if (available() > 0) {
        return true;
    }
    return _rx_event.wait(timeout_ms) && available() > 0;
}

void UARTDriver::uart_irq(void *arg)
{
    UARTDriver *d = static_cast<UARTDriver *>(arg);
    USART_TypeDef *u = d->_cfg.uart;
    const uint32_t isr = u->ISR;
    u->ICR = USART_ICR_IDLECF | USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    if (isr & USART_ISR_IDLE) {
        d->_rx_event.signal_ISR();
    }
}

void UARTDriver::rx_dma_irq(void *arg)
{
    UARTDriver *d = static_cast<UARTDriver *>(arg);
    const uint32_t csr = d->_rx_dma->CSR;
    d->_rx_dma->CFCR = csr & 0x7F00U;
    if (csr & (DMA_CSR_DTEF_Msk | DMA_CSR_ULEF_Msk | DMA_CSR_USEF_Msk)) {
        return;         // the channel stopped; the port stays silent (diagnosed on the bench)
    }
    d->_rx_event.signal_ISR();
}

// ---- transmit ----
uint32_t UARTDriver::txspace()
{
    return TX_SIZE - 1U - ((_tx_head - _tx_tail) & (TX_SIZE - 1U));
}

uint32_t UARTDriver::write(const uint8_t *buf, uint32_t len)
{
    if (!_open) {
        return 0;
    }
    WITH_SEMAPHORE(_write_sem);
    const uint32_t n = MIN_U32(txspace(), len);
    uint32_t head = _tx_head;
    for (uint32_t done = 0; done < n;) {
        const uint32_t chunk = MIN_U32(n - done, TX_SIZE - head);
        memcpy(&_tx_buf[head], buf + done, chunk);
        dcache_clean(&_tx_buf[head], chunk);
        head = (head + chunk) & (TX_SIZE - 1U);
        done += chunk;
    }
    __DSB();
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    _tx_head = head;
    if (_tx_inflight == 0) {
        tx_kick();
    }
    __set_PRIMASK(primask);
    _tx_bytes += n;
    _tx_dropped += len - n;
    return n;
}

void UARTDriver::tx_kick()
{
    const uint32_t tail = _tx_tail;
    const uint32_t pending = (_tx_head - tail) & (TX_SIZE - 1U);
    if (pending == 0) {
        _tx_inflight = 0;
        return;
    }
    const uint32_t n = MIN_U32(pending, TX_SIZE - tail);     // contiguous piece
    _tx_inflight = n;
    DMA_Channel_TypeDef *t = _tx_dma;
    t->CFCR = 0x7F00U;
    t->CBR1 = n;
    t->CSAR = uint32_t(reinterpret_cast<uintptr_t>(&_tx_buf[tail]));
    t->CCR = DMA_CCR_TCIE_Msk | DMA_ERRORS | (DMA_MEM_PORT << DMA_CCR_LAP_Pos) | DMA_CCR_EN_Msk;
}

void UARTDriver::tx_dma_irq(void *arg)
{
    UARTDriver *d = static_cast<UARTDriver *>(arg);
    const uint32_t csr = d->_tx_dma->CSR;
    d->_tx_dma->CFCR = csr & 0x7F00U;
    // on an error the block is dropped too: keeps the port moving
    d->_tx_tail = (d->_tx_tail + d->_tx_inflight) & (TX_SIZE - 1U);
    d->tx_kick();
}

// ---- the board's ports (board_config.h) ----
#if HAL_N6_SERIAL1_ENABLED
static const UARTConfig serial1_cfg {
    "SERIAL1", HAL_N6_SERIAL1_UART, HAL_N6_SERIAL1_IRQ,
    &RCC->HAL_N6_SERIAL1_ENR, HAL_N6_SERIAL1_ENBIT, HAL_N6_SERIAL1_KERNEL_HZ,
    HAL_N6_SERIAL1_REQ_RX, HAL_N6_SERIAL1_REQ_TX,
    HAL_N6_SERIAL1_TX_PORT, HAL_N6_SERIAL1_TX_PIN, HAL_N6_SERIAL1_RX_PORT, HAL_N6_SERIAL1_RX_PIN,
    HAL_N6_SERIAL1_AF,
};
static UARTDriver serial1(serial1_cfg);
#endif
#if HAL_N6_SERIAL2_ENABLED
static const UARTConfig serial2_cfg {
    "SERIAL2", HAL_N6_SERIAL2_UART, HAL_N6_SERIAL2_IRQ,
    &RCC->HAL_N6_SERIAL2_ENR, HAL_N6_SERIAL2_ENBIT, HAL_N6_SERIAL2_KERNEL_HZ,
    HAL_N6_SERIAL2_REQ_RX, HAL_N6_SERIAL2_REQ_TX,
    HAL_N6_SERIAL2_TX_PORT, HAL_N6_SERIAL2_TX_PIN, HAL_N6_SERIAL2_RX_PORT, HAL_N6_SERIAL2_RX_PIN,
    HAL_N6_SERIAL2_AF,
};
static UARTDriver serial2(serial2_cfg);
#endif

UARTDriver *serial_port(uint8_t index)
{
    switch (index) {
#if HAL_N6_SERIAL1_ENABLED
    case 1: return &serial1;
#endif
#if HAL_N6_SERIAL2_ENABLED
    case 2: return &serial2;
#endif
    default: return nullptr;
    }
}

} // namespace HALN6

#endif
