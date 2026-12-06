// SPDX-License-Identifier: GPL-3.0-or-later
// USART with GPDMA on both directions. Internal to NP_HAL_N6.
#pragma once

#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "n6_regs.h"

namespace HALN6 {

struct UARTConfig {
    const char *name;
    USART_TypeDef *uart;
    IRQn_Type irq;
    volatile uint32_t *clk_enr;     // RCC_xxxENSR register
    uint32_t clk_bit;
    uint32_t (*kernel_hz)();        // the USART's kernel clock (its bus clock)
    uint8_t req_rx, req_tx;         // GPDMA1 request lines
    GPIO_TypeDef *tx_port; uint8_t tx_pin;
    GPIO_TypeDef *rx_port; uint8_t rx_pin;
    uint8_t af;
};

class UARTDriver : public NP_HAL::UARTDriver {
public:
    explicit UARTDriver(const UARTConfig &cfg) : _cfg(cfg) {}

    bool begin(uint32_t baud) override;
    bool is_open() const override { return _open; }
    uint32_t available() override;
    uint32_t read(uint8_t *buf, uint32_t len) override;
    bool wait_data(uint32_t timeout_ms) override;
    uint32_t txspace() override;
    uint32_t write(const uint8_t *buf, uint32_t len) override;
    const char *name() const override { return _cfg.name; }

    static constexpr uint32_t RX_SIZE = 2048;      // power of 2
    static constexpr uint32_t TX_SIZE = 4096;      // power of 2

private:
    static void uart_irq(void *arg);
    static void rx_dma_irq(void *arg);
    static void tx_dma_irq(void *arg);
    void tx_kick();                 // interrupts off
    uint32_t rx_head() const;

    // linked-list item that restarts the RX block: CBR1, CDAR, CLLR
    struct alignas(32) RxNode {
        uint32_t cbr1;
        uint32_t cdar;
        uint32_t cllr;
    };

    const UARTConfig &_cfg;
    bool _open;
    DMA_Channel_TypeDef *_rx_dma;
    DMA_Channel_TypeDef *_tx_dma;
    RxNode _rx_node;
    uint32_t _rx_tail;
    alignas(32) uint8_t _rx_buf[RX_SIZE];
    alignas(32) uint8_t _tx_buf[TX_SIZE];
    volatile uint32_t _tx_head;     // written by threads
    volatile uint32_t _tx_tail;     // advanced by the DMA interrupt
    volatile uint32_t _tx_inflight; // bytes in the running DMA block, 0 = idle
    NP_HAL::Semaphore _write_sem;
    NP_HAL::BinarySemaphore _rx_event;
};

UARTDriver *serial_port(uint8_t index);

} // namespace HALN6

#endif
