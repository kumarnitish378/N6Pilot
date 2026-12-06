// SPDX-License-Identifier: GPL-3.0-or-later
/*
  SD card stand-in: a disk image file, --sd-image=FILE. A missing file is
  created blank, --sd-image-mb=N megabytes (default 64), and NP_Filesystem
  formats it (--sd-format=fat|fat32|exfat to choose the type, else the
  type a card of that size would get). Without --sd-image there is no card (NP_Filesystem then uses a
  host folder, see NP_Filesystem.h).

  The image is a plain FAT / exFAT volume without a partition table:
  Linux mounts it with `mount -o loop`, 7-Zip opens it on Windows.
 */
#pragma once

#include "NP_HAL_SITL.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_SITL

#include <stdio.h>

namespace HALSITL {

class SDCard : public NP_HAL::BlockDevice {
public:
    bool present() const override;
    bool init() override;
    bool ready() const override { return _file != nullptr; }
    uint32_t sector_count() const override { return _sectors; }
    bool read(uint32_t sector, uint8_t *buf, uint32_t count) override;
    bool write(uint32_t sector, const uint8_t *buf, uint32_t count) override;
    bool sync() override;
    const char *info() const override { return _info; }

private:
    bool seek(uint32_t sector, uint32_t count);
    FILE *_file;
    uint32_t _sectors;
    char _info[96];
};

} // namespace HALSITL

#endif
