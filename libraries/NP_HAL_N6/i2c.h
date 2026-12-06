// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Minimal I2C master (polled) for sensor set-up: 16-bit register address,
  auto-increment, 100 kHz. UNTESTED on hardware.
 */
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stm32n6xx.h>

namespace HALN6 {

class I2CMaster {
public:
    struct Pins {
        GPIO_TypeDef *scl_port;
        uint32_t scl_pin;
        GPIO_TypeDef *sda_port;
        uint32_t sda_pin;
        uint32_t af;
    };
    // i2c: I2C1..I2C4, kernel clock PCLK1 (reset default)
    bool init(I2C_TypeDef *i2c, const Pins &pins);
    // addr: 7-bit
    bool write_reg16(uint8_t addr, uint16_t reg, const uint8_t *data, size_t len);
    bool read_reg16(uint8_t addr, uint16_t reg, uint8_t *data, size_t len);

private:
    bool wait_flag(uint32_t flag);
    void recover();
    I2C_TypeDef *_i2c;
};

} // namespace HALN6
