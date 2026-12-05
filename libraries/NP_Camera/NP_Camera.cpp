// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_Camera.h"
#include "NP_Camera_Backend.h"
#include "NP_Camera_DCMIPP.h"
#include "NP_Camera_TestPattern.h"
#include "NP_Camera_UDP.h"

#include <new>
#include <string.h>

extern const NP_HAL::HAL& hal;

NP_Camera *NP_Camera::_singleton;

NP_Camera::NP_Camera()
{
    _singleton = this;
}

NP_Camera::Type NP_Camera::type_from_name(const char *name)
{
    if (name == nullptr) {
        return Type::NONE;
    }
    if (strcmp(name, "udp") == 0) {
        return Type::UDP;
    }
    if (strcmp(name, "testpattern") == 0) {
        return Type::TESTPATTERN;
    }
    if (strcmp(name, "dcmipp") == 0) {
        return Type::DCMIPP;
    }
    return Type::NONE;
}

NP_Camera::Type NP_Camera::default_type()
{
#if NP_CAMERA_DCMIPP_ENABLED
    return Type::DCMIPP;
#elif NP_CAMERA_UDP_ENABLED
    return Type::UDP;
#elif NP_CAMERA_TESTPATTERN_ENABLED
    return Type::TESTPATTERN;
#else
    return Type::NONE;
#endif
}

bool NP_Camera::init(Type type, const NP_HAL::ImageView &nn_input)
{
    if (_backend != nullptr || !nn_input.valid()) {
        return false;
    }
    _nn_input = nn_input;

    switch (type) {
#if NP_CAMERA_UDP_ENABLED
    case Type::UDP: {
        alignas(NP_Camera_UDP) static uint8_t mem[sizeof(NP_Camera_UDP)];
        _backend = new (mem) NP_Camera_UDP(nn_input);
        break;
    }
#endif
#if NP_CAMERA_TESTPATTERN_ENABLED
    case Type::TESTPATTERN: {
        alignas(NP_Camera_TestPattern) static uint8_t mem[sizeof(NP_Camera_TestPattern)];
        _backend = new (mem) NP_Camera_TestPattern(nn_input);
        break;
    }
#endif
#if NP_CAMERA_DCMIPP_ENABLED
    case Type::DCMIPP: {
        alignas(NP_Camera_DCMIPP) static uint8_t mem[sizeof(NP_Camera_DCMIPP)];
        _backend = new (mem) NP_Camera_DCMIPP(nn_input);
        break;
    }
#endif
    default:
        hal.console->printf("Camera: backend %u not in this build\n", unsigned(type));
        return false;
    }

    if (!_backend->init()) {
        hal.console->printf("Camera: %s init failed\n", _backend->name());
        _backend = nullptr;
        return false;
    }
    return true;
}

bool NP_Camera::get_frame(Frame &frame, uint32_t timeout_ms)
{
    if (_backend == nullptr || !_backend->get_frame(frame, timeout_ms)) {
        return false;
    }
    if (!_backend->fills_nn_input()) {
        // scale + convert into the NPU input with the 2D accelerator
        NP_HAL::ImageView dst = _nn_input;
        if (!hal.gfx->blit_scaled(frame.image, dst)) {
            _backend->release();
            return false;
        }
        hal.gfx->wait();
    }
    return true;
}

void NP_Camera::release()
{
    if (_backend != nullptr) {
        _backend->release();
    }
}

bool NP_Camera::send_reply(const uint8_t *data, size_t len)
{
    return _backend != nullptr && _backend->send_reply(data, len);
}

const char *NP_Camera::name() const
{
    return _backend ? _backend->name() : "none";
}

uint32_t NP_Camera::dropped() const
{
    return _backend ? _backend->dropped() : 0;
}
