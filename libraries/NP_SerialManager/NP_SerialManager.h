// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_SerialManager: which protocol runs on which serial port, and at what
  baud rate.

  Defaults come from the build (define them in hwdef.dat or with
  ./waf configure --define):
      NP_SERIAL1_PROTOCOL  NP_SerialManager::PROTOCOL_MAVLINK
      NP_SERIAL1_BAUD      115200
  and SITL takes --serialN-protocol=none|mavlink|raw and --serialN-baud=N.

  Users:
      NP_HAL::UARTDriver *u = NP_SerialManager::get_singleton()->find(NP_SerialManager::Protocol::MAVLINK, 0);
 */
#pragma once

#include <NP_Common/NP_Common.h>
#include <NP_HAL/NP_HAL.h>

#define NP_SERIALMANAGER_PROTOCOL_NONE    0
#define NP_SERIALMANAGER_PROTOCOL_MAVLINK 1
#define NP_SERIALMANAGER_PROTOCOL_RAW     2     // for the application

#ifndef NP_SERIAL1_PROTOCOL
#define NP_SERIAL1_PROTOCOL NP_SERIALMANAGER_PROTOCOL_MAVLINK   // telemetry to the flight controller
#endif
#ifndef NP_SERIAL1_BAUD
#define NP_SERIAL1_BAUD 115200
#endif
#ifndef NP_SERIAL2_PROTOCOL
#define NP_SERIAL2_PROTOCOL NP_SERIALMANAGER_PROTOCOL_NONE
#endif
#ifndef NP_SERIAL2_BAUD
#define NP_SERIAL2_BAUD 115200
#endif
#ifndef NP_SERIAL3_PROTOCOL
#define NP_SERIAL3_PROTOCOL NP_SERIALMANAGER_PROTOCOL_NONE
#endif
#ifndef NP_SERIAL3_BAUD
#define NP_SERIAL3_BAUD 115200
#endif

class NP_SerialManager {
public:
    enum class Protocol : uint8_t {
        NONE = NP_SERIALMANAGER_PROTOCOL_NONE,
        MAVLINK = NP_SERIALMANAGER_PROTOCOL_MAVLINK,
        RAW = NP_SERIALMANAGER_PROTOCOL_RAW,
    };

    NP_SerialManager();
    CLASS_NO_COPY(NP_SerialManager);
    static NP_SerialManager *get_singleton() { return _singleton; }

    // opens every port that has a protocol; call once from setup()
    void init();

    // the instance-th open port running protocol p (0 = first), nullptr if none
    NP_HAL::UARTDriver *find(Protocol p, uint8_t instance = 0) const;
    // serial index of that port (1..), 0 if none
    uint8_t find_index(Protocol p, uint8_t instance = 0) const;

    static const char *protocol_name(Protocol p);

private:
    static NP_SerialManager *_singleton;
    static constexpr uint8_t NUM = NP_HAL::HAL::MAX_SERIALS;
    struct Port {
        NP_HAL::UARTDriver *uart;
        Protocol protocol;
        uint32_t baud;
    };
    Port _ports[NUM];
    bool _initialised;
};
