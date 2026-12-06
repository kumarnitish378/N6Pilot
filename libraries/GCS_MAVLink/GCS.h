// SPDX-License-Identifier: GPL-3.0-or-later
/*
  GCS_MAVLink: MAVLink v2 (common dialect, generated from modules/mavlink at
  configure time) so an N6Pilot board can work next to any MAVLink flight
  controller as a companion computer / smart camera.

  Links (every message goes out on all of them):
    - serial ports that NP_SerialManager runs MAVLink on (SERIAL1 = the
      flight controller's TELEM port by default)
    - UDP to --mavlink-to=ip:port (SITL default 127.0.0.1:14550, where
      QGroundControl / MAVProxy listen), on boards with a network

  Sends:
    - HEARTBEAT as MAV_TYPE_ONBOARD_CONTROLLER, component ONBOARD_COMPUTER
    - CAMERA_TRACKING_IMAGE_STATUS, NAMED_VALUE_INT, STATUSTEXT
    - guidance for following a target: SET_POSITION_TARGET_LOCAL_NED
      (body-frame velocity + yaw rate) and COMMAND_LONG
  Receives: the autopilot's HEARTBEAT (mode, armed), ATTITUDE,
  GLOBAL_POSITION_INT -> vehicle(); other messages go to a handler.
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

struct __mavlink_message;

class GCS {
public:
    GCS();
    CLASS_NO_COPY(GCS);

    static GCS *get_singleton() { return _singleton; }

    // opens the links; NP_SerialManager::init() must have run
    bool init();
    bool enabled() const { return _num_links > 0; }

    // heartbeat, incoming messages; call from one thread only (every 10..50 ms)
    void update();

    void send_named_value_int(const char *name, int32_t value);
    void send_named_value_float(const char *name, float value);
    // box normalized 0..1; nothing tracked if count == 0
    void send_tracking_image_status(bool tracking, float x0, float y0, float x1, float y1);
    void send_text(uint8_t severity, const char *text);

    // velocity in the body frame (m/s, x forward, y right, z down) and yaw
    // rate (rad/s), for the autopilot's guided mode
    void send_velocity_body(float vx, float vy, float vz, float yaw_rate);
    void send_command_long(uint16_t command, float p1 = 0, float p2 = 0, float p3 = 0,
                           float p4 = 0, float p5 = 0, float p6 = 0, float p7 = 0);
    // a message packed by the caller (GCS_MAVLink.h)
    void send_message(const __mavlink_message &msg);

    struct Vehicle {
        bool seen;                  // autopilot heartbeat received
        uint8_t sysid, compid;
        uint8_t base_mode;
        uint32_t custom_mode;       // autopilot-specific flight mode
        bool armed;
        bool guided;                // accepts guidance (MAV_MODE_FLAG_GUIDED_ENABLED)
        uint32_t last_heartbeat_ms;
        float roll, pitch, yaw;     // rad
        uint32_t attitude_ms;
        float rel_alt;              // m above home
        float vx, vy, vz;           // m/s NED
        uint32_t position_ms;
    };
    const Vehicle &vehicle() const { return _vehicle; }

    // called for every message received (in update()'s thread)
    typedef void (*Handler)(const __mavlink_message &msg, void *arg);
    void set_handler(Handler fn, void *arg) { _handler = fn; _handler_arg = arg; }

    uint8_t sysid() const { return _sysid; }
    uint32_t packets_received() const { return _rx_packets; }

private:
    static GCS *_singleton;

    struct Link {
        NP_HAL::UARTDriver *uart;       // or
        NP_HAL::UDPSocket *sock;
        NP_HAL::UDPSocket::Address dst;
        uint8_t chan;
    };

    void send_heartbeat();
    void send_buffer(const uint8_t *buf, uint16_t len);
    void handle_message(const __mavlink_message &msg);
    bool open_udp();

    static constexpr uint8_t MAX_LINKS = 4;
    Link _links[MAX_LINKS];
    uint8_t _num_links;
    uint8_t _sysid = GCS_MAVLINK_SYSID;
    uint32_t _last_heartbeat_ms;
    uint32_t _rx_packets;
    Vehicle _vehicle;
    Handler _handler;
    void *_handler_arg;
    NP_HAL::Semaphore _send_sem;        // sends may come from several threads
};

#endif // HAL_GCS_ENABLED
