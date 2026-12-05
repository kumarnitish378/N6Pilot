// SPDX-License-Identifier: GPL-3.0-or-later
/*
  GCS_MAVLink: MAVLink v2 (ArduPilot "ardupilotmega" dialect, generated from
  modules/mavlink at configure time) so an N6Pilot board can sit next to an
  ArduPilot flight controller as a companion computer / smart camera:

    - HEARTBEAT as MAV_TYPE_ONBOARD_CONTROLLER, component ONBOARD_COMPUTER
    - CAMERA_TRACKING_IMAGE_STATUS with the best detection (normalized box)
    - NAMED_VALUE_INT "DET_CNT" with the number of detections

  Transport: UDP to --mavlink-to=ip:port (default 127.0.0.1:14550, where
  QGroundControl / MAVProxy / Mission Planner listen). UART transport to the
  flight controller (TELEM port) comes with the STM32N6 USART driver.
 */
#pragma once

#include <NP_Common/NP_Common.h>
#include <NP_HAL/NP_HAL.h>

#if HAL_GCS_ENABLED

#ifndef GCS_MAVLINK_DEFAULT_HOST
#define GCS_MAVLINK_DEFAULT_HOST "127.0.0.1"
#endif
#ifndef GCS_MAVLINK_DEFAULT_PORT
#define GCS_MAVLINK_DEFAULT_PORT 14550
#endif
#ifndef GCS_MAVLINK_SYSID
#define GCS_MAVLINK_SYSID 1         // same system as the vehicle's autopilot
#endif

class GCS {
public:
    GCS();
    CLASS_NO_COPY(GCS);

    static GCS *get_singleton() { return _singleton; }

    bool init();
    bool enabled() const { return _sock != nullptr; }

    // call from the main loop: heartbeat, incoming messages
    void update();

    void send_named_value_int(const char *name, int32_t value);
    // box normalized 0..1; nothing tracked if count == 0
    void send_tracking_image_status(bool tracking, float x0, float y0, float x1, float y1);
    void send_text(uint8_t severity, const char *text);

    uint32_t packets_received() const { return _rx_packets; }

private:
    static GCS *_singleton;

    void send_heartbeat();
    void send_buffer(const uint8_t *buf, uint16_t len);

    NP_HAL::UDPSocket *_sock = nullptr;
    NP_HAL::UDPSocket::Address _dst {};
    uint8_t _sysid = GCS_MAVLINK_SYSID;
    uint32_t _last_heartbeat_ms = 0;
    uint32_t _rx_packets = 0;
};

#endif // HAL_GCS_ENABLED
