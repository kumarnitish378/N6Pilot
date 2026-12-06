// SPDX-License-Identifier: GPL-3.0-or-later
/*
  A storage device addressed in 512-byte sectors: the SD card. NP_Filesystem
  puts a FAT / exFAT filesystem on it; applications use NP_Filesystem, not
  this interface.

    STM32N6   microSD slot (SDMMC2, 4-bit bus, DMA)
    SITL      an image file, --sd-image=FILE

  Calls may block (SD card I/O); one thread at a time (NP_Filesystem holds a lock).
 */
#pragma once

#include <stdint.h>
#include <stddef.h>

class NP_HAL::BlockDevice {
public:
    static constexpr uint32_t SECTOR_SIZE = 512;

    // card inserted (card-detect switch); true where there is no switch
    virtual bool present() const = 0;

    // (re)initialises the card; true when it is ready for read() / write()
    virtual bool init() = 0;
    virtual bool ready() const = 0;

    // capacity in sectors (0 until init() succeeds)
    virtual uint32_t sector_count() const = 0;
    // smallest unit the card erases, in sectors (FAT alignment when formatting)
    virtual uint32_t erase_block_sectors() const { return 1; }

    // any buffer alignment; count >= 1
    virtual bool read(uint32_t sector, uint8_t *buf, uint32_t count) = 0;
    virtual bool write(uint32_t sector, const uint8_t *buf, uint32_t count) = 0;
    // everything written is on the medium
    virtual bool sync() { return true; }

    // short description of the last error, or of the card after init()
    virtual const char *info() const { return ""; }
};
