// SPDX-License-Identifier: GPL-3.0-or-later
// Ethernet MAC (ETH1) + RTL8211F PHY, used by Network.cpp. Internal to NP_HAL_N6.
#pragma once

#include <stdint.h>
#include <stddef.h>

namespace HALN6 {

// clocks, pins, MAC, DMA rings; false if the MAC does not come out of reset
// (it needs the PHY's RX clock)
bool eth_init(const uint8_t mac[6], void (*irq_cb)(void *), void *arg);

// PHY state; when the link comes up the MAC is set to the negotiated speed
bool eth_link_update(bool &up, uint32_t &mbps);

// received frame: pointer valid until eth_rx_release(); 0 if none
uint32_t eth_rx_peek(const uint8_t **frame);
void eth_rx_release();

// copies one frame (scatter list) into a TX buffer and queues it; false if
// no descriptor is free
bool eth_tx(const uint8_t *const *parts, const uint16_t *lens, uint8_t nparts);

} // namespace HALN6
