// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_Display.h"
#include "NP_Display_Backend.h"
#include "NP_Display_LTDC.h"
#include "NP_Display_UDP.h"

#include <new>
#include <string.h>

extern const NP_HAL::HAL& hal;

NP_Display *NP_Display::_singleton;

// RGB565 framebuffers; external PSRAM on the STM32N6 (750 KB each). The
// second one is only used by double-buffered backends (LTDC).
static uint8_t framebuffer[2][NP_Display::WIDTH * NP_Display::HEIGHT * 2] HAL_EXT_RAM_SECTION NP_ALIGNED(HAL_CACHE_LINE_SIZE);

NP_Display::NP_Display()
{
    _singleton = this;
}

NP_Display::Type NP_Display::type_from_name(const char *name)
{
    if (name == nullptr) {
        return Type::NONE;
    }
    if (strcmp(name, "udp") == 0) {
        return Type::UDP;
    }
    if (strcmp(name, "ltdc") == 0) {
        return Type::LTDC;
    }
    return Type::NONE;
}

NP_Display::Type NP_Display::default_type()
{
#if NP_DISPLAY_LTDC_ENABLED
    return Type::LTDC;
#elif NP_DISPLAY_UDP_ENABLED
    return Type::UDP;
#else
    return Type::NONE;
#endif
}

bool NP_Display::init(Type type)
{
    if (_backend != nullptr) {
        return false;
    }
    switch (type) {
    case Type::NONE:
        return true;        // results only, nothing drawn
#if NP_DISPLAY_UDP_ENABLED
    case Type::UDP: {
        alignas(NP_Display_UDP) static uint8_t mem[sizeof(NP_Display_UDP)];
        _backend = new (mem) NP_Display_UDP();
        break;
    }
#endif
#if NP_DISPLAY_LTDC_ENABLED
    case Type::LTDC: {
        alignas(NP_Display_LTDC) static uint8_t mem[sizeof(NP_Display_LTDC)];
        _backend = new (mem) NP_Display_LTDC();
        break;
    }
#endif
    default:
        hal.console->printf("Display: backend %u not in this build\n", unsigned(type));
        return false;
    }
    _fb = NP_HAL::ImageView::make(framebuffer[0], WIDTH, HEIGHT, NP_HAL::PixelFormat::RGB565);
    if (!_backend->init(_fb)) {
        hal.console->printf("Display: %s init failed\n", _backend->name());
        _backend = nullptr;
        return false;
    }
    return true;
}

void NP_Display::draw_image(const NP_HAL::ImageView &img)
{
    if (_backend != nullptr) {
        _backend->wait_ready();         // the back buffer may still be on screen
        hal.gfx->blit_scaled(img, _fb);
    }
}

void NP_Display::draw_box(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb, uint8_t t)
{
    if (_backend == nullptr) {
        return;
    }
    hal.gfx->fill_rect(_fb, x, y, w, t, rgb);               // top
    hal.gfx->fill_rect(_fb, x, y + h - t, w, t, rgb);       // bottom
    hal.gfx->fill_rect(_fb, x, y, t, h, rgb);               // left
    hal.gfx->fill_rect(_fb, x + w - t, y, t, h, rgb);       // right
}

void NP_Display::present(uint32_t frame_id)
{
    if (_backend == nullptr) {
        return;
    }
    hal.gfx->wait();
    // LTDC / DMA read the framebuffer from memory
    hal.util->cache_clean(_fb.data, _fb.size_bytes());
    _backend->present(_fb, frame_id);
    if (_backend->double_buffered()) {
        _fb.data = _fb.data == framebuffer[0] ? framebuffer[1] : framebuffer[0];
    }
}

const char *NP_Display::name() const
{
    return _backend ? _backend->name() : "none";
}
