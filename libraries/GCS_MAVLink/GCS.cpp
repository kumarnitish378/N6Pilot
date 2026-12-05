// SPDX-License-Identifier: GPL-3.0-or-later
#include "GCS.h"

#if HAL_GCS_ENABLED

#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Waddress-of-packed-member"
#include <mavlink/v2.0/ardupilotmega/mavlink.h>
#pragma GCC diagnostic pop

extern const NP_HAL::HAL& hal;

GCS *GCS::_singleton;

static constexpr uint8_t COMPID = MAV_COMP_ID_ONBOARD_COMPUTER;
static constexpr mavlink_channel_t CHAN = MAVLINK_COMM_0;

GCS::GCS()
{
    _singleton = this;
}

bool GCS::init()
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
    const char *sysid = hal.util->get_option("sysid");
    if (sysid != nullptr) {
        _sysid = uint8_t(atoi(sysid));
    }
    if (!NP_HAL::UDPSocket::parse_address(ip, port, _dst)) {
        return false;
    }
    _sock = hal.net->udp_socket();
    if (_sock == nullptr) {
        return false;
    }
    hal.console->printf("MAVLink: sysid %u compid %u to %s:%u\n", unsigned(_sysid), unsigned(COMPID),
                        ip, unsigned(port));
    send_heartbeat();
    return true;
}

void GCS::send_buffer(const uint8_t *buf, uint16_t len)
{
    if (_sock != nullptr) {
        _sock->sendto(buf, len, _dst);
    }
}

void GCS::send_heartbeat()
{
    mavlink_message_t msg;
    uint8_t buf[MAVLINK_MAX_PACKET_LEN];
    mavlink_msg_heartbeat_pack_chan(_sysid, COMPID, CHAN, &msg, MAV_TYPE_ONBOARD_CONTROLLER,
                                    MAV_AUTOPILOT_INVALID, 0, 0, MAV_STATE_ACTIVE);
    send_buffer(buf, mavlink_msg_to_send_buffer(buf, &msg));
    _last_heartbeat_ms = NP_HAL::millis();
}

void GCS::update()
{
    if (_sock == nullptr) {
        return;
    }
    if (NP_HAL::millis() - _last_heartbeat_ms >= 1000) {
        send_heartbeat();
    }
    // drain incoming datagrams (GCS heartbeats, requests); parsed, not acted on yet
    uint8_t buf[MAVLINK_MAX_PACKET_LEN];
    NP_HAL::UDPSocket::Address from;
    int32_t n;
    while ((n = _sock->recvfrom(buf, sizeof(buf), from, 0)) > 0) {
        mavlink_message_t msg;
        mavlink_status_t status;
        for (int32_t i = 0; i < n; i++) {
            if (mavlink_parse_char(MAVLINK_COMM_1, buf[i], &msg, &status)) {
                _rx_packets++;
            }
        }
    }
}

void GCS::send_named_value_int(const char *name, int32_t value)
{
    if (_sock == nullptr) {
        return;
    }
    char n[10] {};      // not NUL-terminated when 10 chars long, as MAVLink allows
    memcpy(n, name, strnlen(name, sizeof(n)));
    mavlink_message_t msg;
    uint8_t buf[MAVLINK_MAX_PACKET_LEN];
    mavlink_msg_named_value_int_pack_chan(_sysid, COMPID, CHAN, &msg, NP_HAL::millis(), n, value);
    send_buffer(buf, mavlink_msg_to_send_buffer(buf, &msg));
}

void GCS::send_tracking_image_status(bool tracking, float x0, float y0, float x1, float y1)
{
    if (_sock == nullptr) {
        return;
    }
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
    uint8_t buf[MAVLINK_MAX_PACKET_LEN];
    mavlink_msg_camera_tracking_image_status_encode_chan(_sysid, COMPID, CHAN, &msg, &s);
    send_buffer(buf, mavlink_msg_to_send_buffer(buf, &msg));
}

void GCS::send_text(uint8_t severity, const char *text)
{
    if (_sock == nullptr) {
        return;
    }
    char t[50] {};
    memcpy(t, text, strnlen(text, sizeof(t)));
    mavlink_message_t msg;
    uint8_t buf[MAVLINK_MAX_PACKET_LEN];
    mavlink_msg_statustext_pack_chan(_sysid, COMPID, CHAN, &msg, severity, t, 0, 0);
    send_buffer(buf, mavlink_msg_to_send_buffer(buf, &msg));
}

#endif // HAL_GCS_ENABLED
