// SPDX-License-Identifier: GPL-3.0-or-later
#include "GCS.h"

#if HAL_GCS_ENABLED

#include <stdlib.h>
#include <string.h>

#include "GCS_MAVLink.h"
#include <NP_SerialManager/NP_SerialManager.h>

extern const NP_HAL::HAL& hal;

GCS *GCS::_singleton;

static constexpr uint8_t COMPID = MAV_COMP_ID_ONBOARD_COMPUTER;
static constexpr mavlink_channel_t TX_CHAN = MAVLINK_COMM_0;

GCS::GCS()
{
    _singleton = this;
}

bool GCS::open_udp()
{
    if (hal.net == nullptr) {
        return false;
    }
    char ip[32] = GCS_MAVLINK_DEFAULT_HOST;
    uint16_t port = GCS_MAVLINK_DEFAULT_PORT;
    const char *opt = hal.util->get_option("mavlink-to");
    if (opt != nullptr) {
        if (strcmp(opt, "none") == 0) {
            return false;
        }
        const char *colon = strchr(opt, ':');
        const size_t n = colon ? size_t(colon - opt) : strlen(opt);
        if (n == 0 || n >= sizeof(ip)) {
            return false;
        }
        memcpy(ip, opt, n);
        ip[n] = 0;
        if (colon) {
            port = uint16_t(atoi(colon + 1));
        }
    }
    Link &l = _links[_num_links];
    if (!NP_HAL::UDPSocket::parse_address(ip, port, l.dst)) {
        return false;
    }
    l.sock = hal.net->udp_socket();
    if (l.sock == nullptr) {
        return false;
    }
    l.chan = _num_links + 1;
    _num_links++;
    hal.console->printf("MAVLink: UDP to %s:%u\n", ip, unsigned(port));
    return true;
}

bool GCS::init()
{
    const char *sysid = hal.util->get_option("sysid");
    if (sysid != nullptr) {
        _sysid = uint8_t(atoi(sysid));
    }
    // serial links first: the flight controller
    NP_SerialManager *sm = NP_SerialManager::get_singleton();
    for (uint8_t i = 0; sm != nullptr && _num_links < MAX_LINKS - 1; i++) {
        NP_HAL::UARTDriver *u = sm->find(NP_SerialManager::Protocol::MAVLINK, i);
        if (u == nullptr) {
            break;
        }
        Link &l = _links[_num_links];
        l.uart = u;
        l.chan = _num_links + 1;
        _num_links++;
        hal.console->printf("MAVLink: on %s\n", u->name());
    }
    open_udp();
    if (_num_links == 0) {
        return false;
    }
    hal.console->printf("MAVLink: sysid %u compid %u\n", unsigned(_sysid), unsigned(COMPID));
    send_heartbeat();
    return true;
}

void GCS::send_buffer(const uint8_t *buf, uint16_t len)
{
    for (uint8_t i = 0; i < _num_links; i++) {
        Link &l = _links[i];
        if (l.uart != nullptr) {
            if (l.uart->txspace() >= len) {     // whole packets only
                l.uart->write(buf, len);
            }
        } else if (l.sock != nullptr) {
            l.sock->sendto(buf, len, l.dst);
        }
    }
}

void GCS::send_message(const mavlink_message_t &msg)
{
    if (_num_links == 0) {
        return;
    }
    uint8_t buf[MAVLINK_MAX_PACKET_LEN];
    const uint16_t len = mavlink_msg_to_send_buffer(buf, &msg);
    WITH_SEMAPHORE(_send_sem);
    send_buffer(buf, len);
}

void GCS::send_heartbeat()
{
    mavlink_message_t msg;
    mavlink_msg_heartbeat_pack_chan(_sysid, COMPID, TX_CHAN, &msg, MAV_TYPE_ONBOARD_CONTROLLER,
                                    MAV_AUTOPILOT_INVALID, 0, 0, MAV_STATE_ACTIVE);
    send_message(msg);
    _last_heartbeat_ms = NP_HAL::millis();
}

void GCS::update()
{
    if (_num_links == 0) {
        return;
    }
    if (NP_HAL::millis() - _last_heartbeat_ms >= 1000) {
        send_heartbeat();
    }
    uint8_t buf[512];
    for (uint8_t i = 0; i < _num_links; i++) {
        Link &l = _links[i];
        for (;;) {
            int32_t n = 0;
            if (l.uart != nullptr) {
                n = int32_t(l.uart->read(buf, sizeof(buf)));
            } else {
                NP_HAL::UDPSocket::Address from;
                n = l.sock->recvfrom(buf, sizeof(buf), from, 0);
            }
            if (n <= 0) {
                break;
            }
            mavlink_message_t msg;
            mavlink_status_t status;
            for (int32_t k = 0; k < n; k++) {
                if (mavlink_parse_char(l.chan, buf[k], &msg, &status)) {
                    _rx_packets++;
                    handle_message(msg);
                }
            }
        }
    }
}

void GCS::handle_message(const mavlink_message_t &msg)
{
    const uint32_t now = NP_HAL::millis();
    switch (msg.msgid) {
    case MAVLINK_MSG_ID_HEARTBEAT: {
        mavlink_heartbeat_t hb;
        mavlink_msg_heartbeat_decode(&msg, &hb);
        if (hb.autopilot == MAV_AUTOPILOT_INVALID || hb.type == MAV_TYPE_GCS) {
            break;      // not a flight controller
        }
        _vehicle.seen = true;
        _vehicle.sysid = msg.sysid;
        _vehicle.compid = msg.compid;
        _vehicle.base_mode = hb.base_mode;
        _vehicle.custom_mode = hb.custom_mode;
        _vehicle.armed = (hb.base_mode & MAV_MODE_FLAG_SAFETY_ARMED) != 0;
        _vehicle.guided = (hb.base_mode & MAV_MODE_FLAG_GUIDED_ENABLED) != 0;
        _vehicle.last_heartbeat_ms = now;
        break;
    }
    case MAVLINK_MSG_ID_ATTITUDE: {
        if (!_vehicle.seen || msg.sysid != _vehicle.sysid) {
            break;
        }
        mavlink_attitude_t a;
        mavlink_msg_attitude_decode(&msg, &a);
        _vehicle.roll = a.roll;
        _vehicle.pitch = a.pitch;
        _vehicle.yaw = a.yaw;
        _vehicle.attitude_ms = now;
        break;
    }
    case MAVLINK_MSG_ID_GLOBAL_POSITION_INT: {
        if (!_vehicle.seen || msg.sysid != _vehicle.sysid) {
            break;
        }
        mavlink_global_position_int_t p;
        mavlink_msg_global_position_int_decode(&msg, &p);
        _vehicle.rel_alt = p.relative_alt * 0.001f;
        _vehicle.vx = p.vx * 0.01f;
        _vehicle.vy = p.vy * 0.01f;
        _vehicle.vz = p.vz * 0.01f;
        _vehicle.position_ms = now;
        break;
    }
    default:
        break;
    }
    if (_handler != nullptr) {
        _handler(msg, _handler_arg);
    }
}

void GCS::send_named_value_int(const char *name, int32_t value)
{
    char n[10] {};      // not NUL-terminated when 10 chars long, as MAVLink allows
    memcpy(n, name, strnlen(name, sizeof(n)));
    mavlink_message_t msg;
    mavlink_msg_named_value_int_pack_chan(_sysid, COMPID, TX_CHAN, &msg, NP_HAL::millis(), n, value);
    send_message(msg);
}

void GCS::send_named_value_float(const char *name, float value)
{
    char n[10] {};
    memcpy(n, name, strnlen(name, sizeof(n)));
    mavlink_message_t msg;
    mavlink_msg_named_value_float_pack_chan(_sysid, COMPID, TX_CHAN, &msg, NP_HAL::millis(), n, value);
    send_message(msg);
}

void GCS::send_tracking_image_status(bool tracking, float x0, float y0, float x1, float y1)
{
    mavlink_camera_tracking_image_status_t s {};
    s.tracking_status = tracking ? CAMERA_TRACKING_STATUS_FLAGS_ACTIVE : CAMERA_TRACKING_STATUS_FLAGS_IDLE;
    s.tracking_mode = CAMERA_TRACKING_MODE_RECTANGLE;
    s.target_data = CAMERA_TRACKING_TARGET_DATA_IN_STATUS;
    s.point_x = s.point_y = s.radius = NAN;
    s.rec_top_x = tracking ? x0 : NAN;
    s.rec_top_y = tracking ? y0 : NAN;
    s.rec_bottom_x = tracking ? x1 : NAN;
    s.rec_bottom_y = tracking ? y1 : NAN;
    mavlink_message_t msg;
    mavlink_msg_camera_tracking_image_status_encode_chan(_sysid, COMPID, TX_CHAN, &msg, &s);
    send_message(msg);
}

void GCS::send_text(uint8_t severity, const char *text)
{
    char t[50] {};
    memcpy(t, text, strnlen(text, sizeof(t)));
    mavlink_message_t msg;
    mavlink_msg_statustext_pack_chan(_sysid, COMPID, TX_CHAN, &msg, severity, t, 0, 0);
    send_message(msg);
}

void GCS::send_velocity_body(float vx, float vy, float vz, float yaw_rate)
{
    // use velocity + yaw rate, ignore position, acceleration and yaw
    const uint16_t mask = POSITION_TARGET_TYPEMASK_X_IGNORE | POSITION_TARGET_TYPEMASK_Y_IGNORE |
                          POSITION_TARGET_TYPEMASK_Z_IGNORE | POSITION_TARGET_TYPEMASK_AX_IGNORE |
                          POSITION_TARGET_TYPEMASK_AY_IGNORE | POSITION_TARGET_TYPEMASK_AZ_IGNORE |
                          POSITION_TARGET_TYPEMASK_YAW_IGNORE;
    mavlink_message_t msg;
    mavlink_msg_set_position_target_local_ned_pack_chan(
        _sysid, COMPID, TX_CHAN, &msg, NP_HAL::millis(), _vehicle.sysid, _vehicle.compid,
        MAV_FRAME_BODY_OFFSET_NED, mask, 0, 0, 0, vx, vy, vz, 0, 0, 0, 0, yaw_rate);
    send_message(msg);
}

void GCS::send_command_long(uint16_t command, float p1, float p2, float p3, float p4, float p5, float p6, float p7)
{
    mavlink_message_t msg;
    mavlink_msg_command_long_pack_chan(_sysid, COMPID, TX_CHAN, &msg, _vehicle.sysid, _vehicle.compid,
                                       command, 0, p1, p2, p3, p4, p5, p6, p7);
    send_message(msg);
}

#endif // HAL_GCS_ENABLED
