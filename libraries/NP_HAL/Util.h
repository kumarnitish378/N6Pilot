// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>

class NP_HAL::Util {
public:
    /*
      Data-cache maintenance around DMA / NPU transfers:
        clean      before a peripheral reads memory the CPU wrote
        invalidate after a peripheral wrote memory the CPU will read
      No-ops where there is no cache coherency issue (SITL).
     */
    virtual void cache_clean(const void *addr, size_t len) { (void)addr; (void)len; }
    virtual void cache_invalidate(void *addr, size_t len) { (void)addr; (void)len; }

    // command line option "--name=value" (SITL), nullptr if not given / not supported
    virtual const char *get_option(const char *name) const { (void)name; return nullptr; }

    // unique id for MAVLink / DroneCAN, 16 bytes
    virtual void get_unique_id(uint8_t id[16]) const;
};
