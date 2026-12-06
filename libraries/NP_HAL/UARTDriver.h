// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Serial port. read() / write() never block: write() takes what fits in the
  transmit buffer and the driver sends it in the background (DMA on the
  board). wait_data() sleeps until bytes arrive.

  hal.serial(n): n = 1.. are the ports the board offers (SERIAL1 = telemetry
  to the flight controller on STM32N6570-DK); NP_SerialManager decides what
  runs on each.
 */
#pragma once

#include <stdint.h>

class NP_HAL::UARTDriver {
public:
    virtual bool begin(uint32_t baud) = 0;
    virtual bool is_open() const = 0;

    virtual uint32_t available() = 0;
    virtual uint32_t read(uint8_t *buf, uint32_t len) = 0;
    virtual bool wait_data(uint32_t timeout_ms) = 0;

    virtual uint32_t txspace() = 0;
    virtual uint32_t write(const uint8_t *buf, uint32_t len) = 0;

    virtual const char *name() const = 0;

    // counters for diagnostics
    uint32_t rx_bytes() const { return _rx_bytes; }
    uint32_t tx_bytes() const { return _tx_bytes; }
    uint32_t tx_dropped() const { return _tx_dropped; }

protected:
    uint32_t _rx_bytes;
    uint32_t _tx_bytes;
    uint32_t _tx_dropped;
};
