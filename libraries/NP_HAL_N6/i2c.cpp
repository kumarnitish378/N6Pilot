// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "i2c.h"
#include "n6_regs.h"

namespace HALN6 {

static constexpr uint32_t TIMEOUT_US = 5000;

bool I2CMaster::init(I2C_TypeDef *i2c, const Pins &pins)
{
    _i2c = i2c;
    if (i2c == I2C1) {
        RCC->APB1ENSR1 = RCC_APB1ENSR1_I2C1ENS_Msk;
    } else if (i2c == I2C2) {
        RCC->APB1ENSR1 = RCC_APB1ENSR1_I2C2ENS_Msk;
    } else if (i2c == I2C3) {
        RCC->APB1ENSR1 = RCC_APB1ENSR1_I2C3ENS_Msk;
    } else {
        return false;
    }
    (void)RCC->APB1ENR1;
    // open drain with pull-ups (the board has external ones too)
    gpio_set_af(pins.scl_port, pins.scl_pin, pins.af, GpioSpeed::LOW, true);
    gpio_set_af(pins.sda_port, pins.sda_pin, pins.af, GpioSpeed::LOW, true);
    pins.scl_port->OTYPER |= 1UL << pins.scl_pin;
    pins.sda_port->OTYPER |= 1UL << pins.sda_pin;

    i2c->CR1 = 0;
    // 100 kHz: prescaled clock ~4 MHz (250 ns), SCLL 5 us, SCLH 4 us
    const uint32_t presc = MIN_U32((pclk1_hz() + 3999999U) / 4000000U, 16U) - 1U;
    i2c->TIMINGR = (presc << I2C_TIMINGR_PRESC_Pos) | (0x4U << I2C_TIMINGR_SCLDEL_Pos) |
                   (0x2U << I2C_TIMINGR_SDADEL_Pos) | (0x0FU << I2C_TIMINGR_SCLH_Pos) |
                   (0x13U << I2C_TIMINGR_SCLL_Pos);
    i2c->CR1 = I2C_CR1_PE;
    return true;
}

bool I2CMaster::wait_flag(uint32_t flag)
{
    const uint64_t t0 = NP_HAL::micros64();
    for (;;) {
        const uint32_t isr = _i2c->ISR;
        if ((isr & flag) != 0) {
            return true;
        }
        if ((isr & I2C_ISR_NACKF) != 0 || NP_HAL::micros64() - t0 > TIMEOUT_US) {
            recover();
            return false;
        }
    }
}

void I2CMaster::recover()
{
    // NACK or stuck: stop, clear flags, reset the peripheral state machine
    _i2c->CR2 |= I2C_CR2_STOP;
    _i2c->ICR = I2C_ICR_NACKCF | I2C_ICR_STOPCF;
    _i2c->CR1 &= ~I2C_CR1_PE;
    (void)_i2c->CR1;
    _i2c->CR1 |= I2C_CR1_PE;
}

bool I2CMaster::write_reg16(uint8_t addr, uint16_t reg, const uint8_t *data, size_t len)
{
    if (len > 253U) {
        return false;
    }
    _i2c->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF;
    _i2c->CR2 = (uint32_t(addr) << (I2C_CR2_SADD_Pos + 1U)) | (uint32_t(len + 2U) << I2C_CR2_NBYTES_Pos) |
                I2C_CR2_AUTOEND | I2C_CR2_START;
    const uint8_t hdr[2] = { uint8_t(reg >> 8), uint8_t(reg) };
    for (size_t i = 0; i < len + 2U; i++) {
        if (!wait_flag(I2C_ISR_TXIS)) {
            return false;
        }
        _i2c->TXDR = i < 2U ? hdr[i] : data[i - 2U];
    }
    if (!wait_flag(I2C_ISR_STOPF)) {
        return false;
    }
    _i2c->ICR = I2C_ICR_STOPCF;
    return true;
}

bool I2CMaster::read_reg16(uint8_t addr, uint16_t reg, uint8_t *data, size_t len)
{
    if (len == 0 || len > 255U) {
        return false;
    }
    _i2c->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF;
    // register address, then a repeated start for the read
    _i2c->CR2 = (uint32_t(addr) << (I2C_CR2_SADD_Pos + 1U)) | (2U << I2C_CR2_NBYTES_Pos) | I2C_CR2_START;
    if (!wait_flag(I2C_ISR_TXIS)) {
        return false;
    }
    _i2c->TXDR = uint8_t(reg >> 8);
    if (!wait_flag(I2C_ISR_TXIS)) {
        return false;
    }
    _i2c->TXDR = uint8_t(reg);
    if (!wait_flag(I2C_ISR_TC)) {
        return false;
    }
    _i2c->CR2 = (uint32_t(addr) << (I2C_CR2_SADD_Pos + 1U)) | (uint32_t(len) << I2C_CR2_NBYTES_Pos) |
                I2C_CR2_RD_WRN | I2C_CR2_AUTOEND | I2C_CR2_START;
    for (size_t i = 0; i < len; i++) {
        if (!wait_flag(I2C_ISR_RXNE)) {
            return false;
        }
        data[i] = uint8_t(_i2c->RXDR);
    }
    if (!wait_flag(I2C_ISR_STOPF)) {
        return false;
    }
    _i2c->ICR = I2C_ICR_STOPCF;
    return true;
}

} // namespace HALN6

#endif
