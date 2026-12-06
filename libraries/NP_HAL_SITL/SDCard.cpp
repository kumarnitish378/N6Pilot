// SPDX-License-Identifier: GPL-3.0-or-later
#include "SDCard.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_SITL

#include <stdlib.h>
#include <string.h>

extern const NP_HAL::HAL& hal;

namespace HALSITL {

static constexpr uint64_t SECTOR = NP_HAL::BlockDevice::SECTOR_SIZE;

static int seek64(FILE *f, uint64_t pos, int whence)
{
#ifdef _WIN32
    return _fseeki64(f, int64_t(pos), whence);
#else
    return fseeko(f, off_t(pos), whence);
#endif
}

static uint64_t tell64(FILE *f)
{
#ifdef _WIN32
    return uint64_t(_ftelli64(f));
#else
    return uint64_t(ftello(f));
#endif
}

bool SDCard::present() const
{
    const char *path = hal.util->get_option("sd-image");
    return path != nullptr && path[0] != 0;
}

bool SDCard::init()
{
    if (_file != nullptr) {
        fclose(_file);
        _file = nullptr;
    }
    _sectors = 0;
    if (!present()) {
        snprintf(_info, sizeof(_info), "no --sd-image");
        return false;
    }
    const char *path = hal.util->get_option("sd-image");
    FILE *f = fopen(path, "r+b");
    if (f == nullptr) {
        // new blank card
        const char *mb_opt = hal.util->get_option("sd-image-mb");
        const uint64_t mb = mb_opt != nullptr ? strtoull(mb_opt, nullptr, 0) : 64U;
        if (mb < 1U || mb > 32768U) {
            snprintf(_info, sizeof(_info), "--sd-image-mb: 1..32768");
            return false;
        }
        f = fopen(path, "w+b");
        if (f == nullptr || seek64(f, mb * 1024U * 1024U - 1U, SEEK_SET) != 0 || fputc(0, f) == EOF ||
            fflush(f) != 0) {
            if (f != nullptr) {
                fclose(f);
            }
            snprintf(_info, sizeof(_info), "cannot create %s", path);
            return false;
        }
    }
    if (seek64(f, 0, SEEK_END) != 0) {
        fclose(f);
        snprintf(_info, sizeof(_info), "cannot read %s", path);
        return false;
    }
    const uint64_t n = tell64(f) / SECTOR;
    if (n == 0 || n > 0xFFFFFFFFULL) {
        fclose(f);
        snprintf(_info, sizeof(_info), "%s: size not usable", path);
        return false;
    }
    _file = f;
    _sectors = uint32_t(n);
    snprintf(_info, sizeof(_info), "image %s, %lu MiB", path, (unsigned long)(n / 2048U));
    return true;
}

bool SDCard::seek(uint32_t sector, uint32_t count)
{
    return _file != nullptr && count != 0 && uint64_t(sector) + count <= _sectors &&
           seek64(_file, uint64_t(sector) * SECTOR, SEEK_SET) == 0;
}

bool SDCard::read(uint32_t sector, uint8_t *buf, uint32_t count)
{
    return seek(sector, count) && fread(buf, SECTOR, count, _file) == count;
}

bool SDCard::write(uint32_t sector, const uint8_t *buf, uint32_t count)
{
    return seek(sector, count) && fwrite(buf, SECTOR, count, _file) == count;
}

bool SDCard::sync()
{
    return _file != nullptr && fflush(_file) == 0;
}

} // namespace HALSITL

#endif
