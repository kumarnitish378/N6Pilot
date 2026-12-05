// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_DroneCAN: a DroneCAN node (libcanard + dronecan_dsdlc generated
  serializers, modules/DroneCAN) so an N6Pilot board shows up on the same CAN
  bus as an ArduPilot flight controller and its peripherals:

    - uavcan.protocol.NodeStatus broadcast at 1 Hz
    - answers uavcan.protocol.GetNodeInfo (name "org.n6pilot.<app>")
    - uavcan.protocol.debug.KeyValue for application values (e.g. "DET_CNT")

  Runs on any hal.can interface (FDCAN on the STM32N6, TODO). Enabled with
  ./waf configure --enable-dronecan.
 */
#pragma once

#include <NP_Common/NP_Common.h>
#include <NP_HAL/NP_HAL.h>

#if HAL_ENABLE_DRONECAN_DRIVERS

#include <canard.h>

#ifndef NP_DRONECAN_NODE_ID
#define NP_DRONECAN_NODE_ID 100
#endif
#ifndef NP_DRONECAN_BITRATE
#define NP_DRONECAN_BITRATE 1000000
#endif

class NP_DroneCAN {
public:
    NP_DroneCAN();
    CLASS_NO_COPY(NP_DroneCAN);

    static NP_DroneCAN *get_singleton() { return _singleton; }

    // node_name: e.g. "org.n6pilot.persondetect"
    bool init(const char *node_name, uint8_t node_id = NP_DRONECAN_NODE_ID);
    bool enabled() const { return _iface != nullptr; }

    // call from the main loop
    void update();

    void send_key_value(const char *key, float value);

private:
    static NP_DroneCAN *_singleton;

    static bool should_accept(const CanardInstance *ins, uint64_t *signature, uint16_t data_type_id,
                              CanardTransferType type, uint8_t source_node_id);
    static void on_reception(CanardInstance *ins, CanardRxTransfer *transfer);

    void send_node_status();
    void handle_get_node_info(CanardRxTransfer *transfer);
    void process_tx();
    void process_rx();

    NP_HAL::CANIface *_iface = nullptr;
    CanardInstance _canard {};
    uint8_t _pool[4096] NP_ALIGNED(8);
    const char *_node_name = "";
    uint32_t _last_status_ms = 0;
    uint32_t _start_ms = 0;
    uint8_t _tid_node_status = 0;
    uint8_t _tid_key_value = 0;
};

#endif // HAL_ENABLE_DRONECAN_DRIVERS
