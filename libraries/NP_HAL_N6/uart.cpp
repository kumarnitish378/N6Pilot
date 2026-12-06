// SPDX-License-Identifier: GPL-3.0-or-later
/*
  GPIO alternate-function setup and the console UART (blocking, polled).
  The console is USART1 on the ST-LINK virtual COM port by default; see
  board_config.h. UNTESTED on hardware.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "n6_regs.h"

namespace HALN6 {

void gpio_set_af(GPIO_TypeDef *port, uint32_t pin, uint32_t af, GpioSpeed speed, bool pull_up)
{
    // GPIOA..GPIOQ are 0x400 apart; the index is the AHB4 enable bit
    const uint32_t index = (uint32_t(reinterpret_cast<uintptr_t>(port)) - GPIOA_BASE) / 0x400U;
    RCC->AHB4ENSR = 1UL << index;
    (void)RCC->AHB4ENR;

    const uint32_t two = pin * 2U;
    port->OTYPER &= ~(1UL << pin);
    set_field(port->OSPEEDR, 3UL << two, two, uint32_t(speed));
    set_field(port->PUPDR, 3UL << two, two, pull_up ? 1U : 0U);
    const uint32_t four = (pin & 7U) * 4U;
    set_field(port->AFR[pin >> 3], 0xFUL << four, four, af);
    set_field(port->MODER, 3UL << two, two, 2U);        // alternate function
}

static void gpio_clock(GPIO_TypeDef *port)
{
    const uint32_t index = (uint32_t(reinterpret_cast<uintptr_t>(port)) - GPIOA_BASE) / 0x400U;
    RCC->AHB4ENSR = 1UL << index;
    (void)RCC->AHB4ENR;
}

void gpio_write(GPIO_TypeDef *port, uint32_t pin, bool high)
{
    port->BSRR = high ? (1UL << pin) : (1UL << (pin + 16U));
}

void gpio_set_output(GPIO_TypeDef *port, uint32_t pin, bool high)
{
    gpio_clock(port);
    gpio_write(port, pin, high);
    const uint32_t two = pin * 2U;
    port->OTYPER &= ~(1UL << pin);
    set_field(port->MODER, 3UL << two, two, 1U);
}

void gpio_set_input(GPIO_TypeDef *port, uint32_t pin, bool pull_up)
{
    gpio_clock(port);
    const uint32_t two = pin * 2U;
    set_field(port->PUPDR, 3UL << two, two, pull_up ? 1U : 0U);
    set_field(port->MODER, 3UL << two, two, 0U);
}

bool gpio_read(GPIO_TypeDef *port, uint32_t pin)
{
    return (port->IDR & (1UL << pin)) != 0U;
}

#if HAL_N6_CONSOLE_ENABLED
static bool _uart_ready;

bool console_uart_init()
{
    RCC->APB2ENSR = RCC_APB2ENSR_USART1ENS_Msk;
    (void)RCC->APB2ENR;
    set_field(RCC->CCIPR13, RCC_CCIPR13_USART1SEL_Msk, RCC_CCIPR13_USART1SEL_Pos, 0U);  // PCLK2

    gpio_set_af(HAL_N6_CONSOLE_TX_PORT, HAL_N6_CONSOLE_TX_PIN, HAL_N6_CONSOLE_AF, GpioSpeed::MEDIUM);
    gpio_set_af(HAL_N6_CONSOLE_RX_PORT, HAL_N6_CONSOLE_RX_PIN, HAL_N6_CONSOLE_AF, GpioSpeed::MEDIUM, true);

    USART1->CR1 = 0;
    USART1->CR2 = 0;
    USART1->CR3 = 0;
    USART1->PRESC = 0;
    // 16x oversampling: BRR = clock / baud, rounded
    USART1->BRR = (pclk2_hz() + HAL_N6_CONSOLE_BAUD / 2U) / HAL_N6_CONSOLE_BAUD;
    USART1->CR1 = USART_CR1_FIFOEN | USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
    _uart_ready = true;
    return true;
}

static void put(uint8_t c)
{
    while ((USART1->ISR & USART_ISR_TXE_TXFNF) == 0) {
    }
    USART1->TDR = c;
}

void console_uart_write(const uint8_t *buf, size_t len)
{
    if (!_uart_ready) {
        return;
    }
    for (size_t i = 0; i < len; i++) {
        if (buf[i] == '\n') {
            put('\r');
        }
        put(buf[i]);
    }
}
#else
bool console_uart_init() { return false; }
void console_uart_write(const uint8_t *, size_t) {}
#endif

} // namespace HALN6

#endif
