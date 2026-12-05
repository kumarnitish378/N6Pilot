// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_DroneCAN.h"

#if HAL_ENABLE_DRONECAN_DRIVERS

#include <string.h>

#include <uavcan.protocol.GetNodeInfo.h>
#include <uavcan.protocol.NodeStatus.h>
#include <uavcan.protocol.debug.KeyValue.h>

extern const NP_HAL::HAL& hal;

NP_DroneCAN *NP_DroneCAN::_singleton;

NP_DroneCAN::NP_DroneCAN()
{
    _singleton = this;
}

bool NP_DroneCAN::init(const char *node_name, uint8_t node_id)
{
    if (hal.can == nullptr) {
        hal.console->printf("DroneCAN: no CAN interface on this board\n");
        return false;
    }
    if (!hal.can->init(NP_DRONECAN_BITRATE)) {
        return false;
    }
    _iface = hal.can;
    _node_name = node_name;
    _start_ms = NP_HAL::millis();
    canardInit(&_canard, _pool, sizeof(_pool), on_reception, should_accept, this);
    canardSetLocalNodeID(&_canard, node_id);
    hal.console->printf("DroneCAN: node %u \"%s\"\n", unsigned(node_id), node_name);
    return true;
}

bool NP_DroneCAN::should_accept(const CanardInstance *ins, uint64_t *signature, uint16_t data_type_id,
                                CanardTransferType type, uint8_t source_node_id)
{
    (void)ins;
    (void)source_node_id;
    if (type == CanardTransferTypeRequest && data_type_id == UAVCAN_PROTOCOL_GETNODEINFO_REQUEST_ID) {
        *signature = UAVCAN_PROTOCOL_GETNODEINFO_REQUEST_SIGNATURE;
        return true;
    }
    return false;
}

void NP_DroneCAN::on_reception(CanardInstance *ins, CanardRxTransfer *transfer)
{
    NP_DroneCAN *self = static_cast<NP_DroneCAN *>(canardGetUserReference(ins));
    if (transfer->transfer_type == CanardTransferTypeRequest &&
        transfer->data_type_id == UAVCAN_PROTOCOL_GETNODEINFO_REQUEST_ID) {
        self->handle_get_node_info(transfer);
    }
}

void NP_DroneCAN::send_node_status()
{
    uavcan_protocol_NodeStatus msg {};
    msg.uptime_sec = (NP_HAL::millis() - _start_ms) / 1000U;
    msg.health = UAVCAN_PROTOCOL_NODESTATUS_HEALTH_OK;
    msg.mode = UAVCAN_PROTOCOL_NODESTATUS_MODE_OPERATIONAL;
    uint8_t buf[UAVCAN_PROTOCOL_NODESTATUS_MAX_SIZE];
    const uint32_t len = uavcan_protocol_NodeStatus_encode(&msg, buf);

    CanardTxTransfer t;
    canardInitTxTransfer(&t);
    t.transfer_type = CanardTransferTypeBroadcast;
    t.data_type_signature = UAVCAN_PROTOCOL_NODESTATUS_SIGNATURE;
    t.data_type_id = UAVCAN_PROTOCOL_NODESTATUS_ID;
    t.inout_transfer_id = &_tid_node_status;
    t.priority = CANARD_TRANSFER_PRIORITY_LOW;
    t.payload = buf;
    t.payload_len = uint16_t(len);
    canardBroadcastObj(&_canard, &t);
}

void NP_DroneCAN::handle_get_node_info(CanardRxTransfer *transfer)
{
    uavcan_protocol_GetNodeInfoResponse rsp {};
    rsp.status.uptime_sec = (NP_HAL::millis() - _start_ms) / 1000U;
    rsp.status.health = UAVCAN_PROTOCOL_NODESTATUS_HEALTH_OK;
    rsp.status.mode = UAVCAN_PROTOCOL_NODESTATUS_MODE_OPERATIONAL;
    rsp.software_version.major = 0;
    rsp.software_version.minor = 1;
    hal.util->get_unique_id(rsp.hardware_version.unique_id);
    const size_t n = strlen(_node_name);
    rsp.name.len = uint8_t(n < sizeof(rsp.name.data) ? n : sizeof(rsp.name.data));
    memcpy(rsp.name.data, _node_name, rsp.name.len);

    static uint8_t buf[UAVCAN_PROTOCOL_GETNODEINFO_RESPONSE_MAX_SIZE];
    const uint32_t len = uavcan_protocol_GetNodeInfoResponse_encode(&rsp, buf);

    CanardTxTransfer t;
    canardInitTxTransfer(&t);
    t.transfer_type = CanardTransferTypeResponse;
    t.data_type_signature = UAVCAN_PROTOCOL_GETNODEINFO_RESPONSE_SIGNATURE;
    t.data_type_id = UAVCAN_PROTOCOL_GETNODEINFO_RESPONSE_ID;
    t.inout_transfer_id = &transfer->transfer_id;
    t.priority = transfer->priority;
    t.payload = buf;
    t.payload_len = uint16_t(len);
    canardRequestOrRespondObj(&_canard, transfer->source_node_id, &t);
}

void NP_DroneCAN::send_key_value(const char *key, float value)
{
    if (_iface == nullptr) {
        return;
    }
    uavcan_protocol_debug_KeyValue msg {};
    msg.value = value;
    const size_t n = strlen(key);
    msg.key.len = uint8_t(n < sizeof(msg.key.data) ? n : sizeof(msg.key.data));
    memcpy(msg.key.data, key, msg.key.len);
    uint8_t buf[UAVCAN_PROTOCOL_DEBUG_KEYVALUE_MAX_SIZE];
    const uint32_t len = uavcan_protocol_debug_KeyValue_encode(&msg, buf);

    CanardTxTransfer t;
    canardInitTxTransfer(&t);
    t.transfer_type = CanardTransferTypeBroadcast;
    t.data_type_signature = UAVCAN_PROTOCOL_DEBUG_KEYVALUE_SIGNATURE;
    t.data_type_id = UAVCAN_PROTOCOL_DEBUG_KEYVALUE_ID;
    t.inout_transfer_id = &_tid_key_value;
    t.priority = CANARD_TRANSFER_PRIORITY_LOWEST;
    t.payload = buf;
    t.payload_len = uint16_t(len);
    canardBroadcastObj(&_canard, &t);
}

void NP_DroneCAN::process_tx()
{
    for (CanardCANFrame *f = canardPeekTxQueue(&_canard); f != nullptr; f = canardPeekTxQueue(&_canard)) {
        NP_HAL_CANFrame out {};
        out.id = f->id & CANARD_CAN_EXT_ID_MASK;
        out.dlc = f->data_len;
        memcpy(out.data, f->data, f->data_len);
        if (!_iface->send(out)) {
            break;              // mailbox full, retry next update
        }
        canardPopTxQueue(&_canard);
    }
}

void NP_DroneCAN::process_rx()
{
    NP_HAL_CANFrame in;
    while (_iface->receive(in, 0)) {
        CanardCANFrame f {};
        f.id = in.id | CANARD_CAN_FRAME_EFF;
        f.data_len = in.dlc > CANARD_CAN_FRAME_MAX_DATA_LEN ? CANARD_CAN_FRAME_MAX_DATA_LEN : in.dlc;
        memcpy(f.data, in.data, f.data_len);
        canardHandleRxFrame(&_canard, &f, NP_HAL::micros64());
    }
}

void NP_DroneCAN::update()
{
    if (_iface == nullptr) {
        return;
    }
    process_rx();
    const uint32_t now = NP_HAL::millis();
    if (now - _last_status_ms >= 1000) {
        _last_status_ms = now;
        send_node_status();
        canardCleanupStaleTransfers(&_canard, NP_HAL::micros64());
    }
    process_tx();
}

#endif // HAL_ENABLE_DRONECAN_DRIVERS
