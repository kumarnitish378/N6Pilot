// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_Filesystem on FatFs (fatfs/, ChaN's FAT / exFAT module), and FatFs'
  disk I/O layer on hal.sdcard. One volume, drive 0.
 */
#include "NP_FS_Backend.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
// ff.h includes <windows.h> on Windows (SITL)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif
extern "C" {
#include "fatfs/ff.h"
#include "fatfs/diskio.h"
}

static NP_HAL::BlockDevice *card()
{
    return NP_HAL::get_HAL().sdcard;
}

// ---- FatFs disk I/O ----
extern "C" DSTATUS disk_status(BYTE pdrv)
{
    NP_HAL::BlockDevice *c = card();
    if (pdrv != 0 || c == nullptr || !c->present()) {
        return STA_NOINIT | STA_NODISK;
    }
    return c->ready() ? 0 : STA_NOINIT;
}

extern "C" DSTATUS disk_initialize(BYTE pdrv)
{
    NP_HAL::BlockDevice *c = card();
    if (pdrv != 0 || c == nullptr || !c->present()) {
        return STA_NOINIT | STA_NODISK;
    }
    if (!c->ready() && !c->init()) {
        return STA_NOINIT;
    }
    return 0;
}

extern "C" DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    NP_HAL::BlockDevice *c = card();
    if (pdrv != 0 || c == nullptr || !c->ready()) {
        return RES_NOTRDY;
    }
    return c->read(uint32_t(sector), buff, count) ? RES_OK : RES_ERROR;
}

extern "C" DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    NP_HAL::BlockDevice *c = card();
    if (pdrv != 0 || c == nullptr || !c->ready()) {
        return RES_NOTRDY;
    }
    return c->write(uint32_t(sector), buff, count) ? RES_OK : RES_ERROR;
}

extern "C" DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    NP_HAL::BlockDevice *c = card();
    if (pdrv != 0 || c == nullptr || !c->ready()) {
        return RES_NOTRDY;
    }
    switch (cmd) {
    case CTRL_SYNC:
        return c->sync() ? RES_OK : RES_ERROR;
    case GET_SECTOR_COUNT:
        *static_cast<LBA_t *>(buff) = c->sector_count();
        return RES_OK;
    case GET_BLOCK_SIZE:
        *static_cast<DWORD *>(buff) = c->erase_block_sectors();
        return RES_OK;
    default:
        return RES_PARERR;
    }
}

// ---- backend ----
static const char *fs_type_name(BYTE t)
{
    switch (t) {
    case FS_FAT12: return "FAT12";
    case FS_FAT16: return "FAT16";
    case FS_FAT32: return "FAT32";
    case FS_EXFAT: return "exFAT";
    default: return "?";
    }
}

static const char *fr_name(FRESULT r)
{
    switch (r) {
    case FR_DISK_ERR: return "disk error";
    case FR_NOT_READY: return "card not ready";
    case FR_NO_FILESYSTEM: return "no FAT/exFAT filesystem on the card";
    default: return "mount failed";
    }
}

class NP_FS_FatFs : public NP_FS_Backend {
public:
    bool mount(char *status, size_t status_len) override;
    void unmount() override;

    bool open(int slot, const char *path, uint8_t flags) override;
    int32_t read(int slot, void *buf, uint32_t len) override;
    int32_t write(int slot, const void *buf, uint32_t len) override;
    bool seek(int slot, uint64_t pos) override { return f_lseek(&_files[slot], FSIZE_t(pos)) == FR_OK; }
    uint64_t tell(int slot) override { return f_tell(&_files[slot]); }
    uint64_t size(int slot) override { return f_size(&_files[slot]); }
    bool sync(int slot) override { return f_sync(&_files[slot]) == FR_OK; }
    bool close(int slot) override { return f_close(&_files[slot]) == FR_OK; }

    bool stat(const char *path, NP_Filesystem::Info &info) override;
    bool mkdir(const char *path) override { return f_mkdir(path) == FR_OK; }
    bool remove(const char *path) override { return f_unlink(path) == FR_OK; }
    bool rename(const char *from, const char *to) override { return f_rename(from, to) == FR_OK; }
    int list(const char *dir, NP_Filesystem::ListFn fn, void *arg) override;
    bool space(uint64_t &total, uint64_t &free) override;

private:
    static bool blank_card();
    FATFS _fs;
    FIL _files[NP_Filesystem::MAX_OPEN];
    DIR _dir;
    FILINFO _info;
};

static NP_FS_FatFs fatfs_backend;

NP_FS_Backend *np_fs_fatfs()
{
    return &fatfs_backend;
}

// sector 0 all zeros: never formatted (a new SITL image)
bool NP_FS_FatFs::blank_card()
{
    static uint8_t sector[NP_HAL::BlockDevice::SECTOR_SIZE];
    NP_HAL::BlockDevice *c = card();
    if (!c->read(0, sector, 1)) {
        return false;
    }
    for (uint8_t b : sector) {
        if (b != 0) {
            return false;
        }
    }
    return true;
}

bool NP_FS_FatFs::mount(char *status, size_t status_len)
{
    NP_HAL::BlockDevice *c = card();
    if (!c->init()) {
        snprintf(status, status_len, "SD card: %s", c->info());
        return false;
    }
    FRESULT r = f_mount(&_fs, "", 1);
#if CONFIG_HAL_BOARD == HAL_BOARD_SITL
    // a new SITL image is formatted; a real card never is without format()
    if (r == FR_NO_FILESYSTEM && blank_card()) {
        if (!np_fs_fatfs_format(status, status_len)) {
            return false;
        }
        r = f_mount(&_fs, "", 1);
    }
#endif
    if (r != FR_OK) {
        snprintf(status, status_len, "SD card (%s): %s", c->info(), fr_name(r));
        return false;
    }
    uint64_t total = 0, free_bytes = 0;
    space(total, free_bytes);
    snprintf(status, status_len, "%s, %lu of %lu MiB free, SD card %s", fs_type_name(_fs.fs_type),
             (unsigned long)(free_bytes >> 20), (unsigned long)(total >> 20), c->info());
    return true;
}

void NP_FS_FatFs::unmount()
{
    f_mount(nullptr, "", 0);
}

bool NP_FS_FatFs::open(int slot, const char *path, uint8_t flags)
{
    BYTE mode = 0;
    if ((flags & NP_Filesystem::FS_READ) != 0) {
        mode |= FA_READ;
    }
    if ((flags & NP_Filesystem::FS_WRITE) != 0) {
        mode |= FA_WRITE;
    }
    const bool create = (flags & NP_Filesystem::FS_CREATE) != 0;
    const bool truncate = (flags & NP_Filesystem::FS_TRUNCATE) != 0;
    if (create) {
        mode |= truncate ? FA_CREATE_ALWAYS : FA_OPEN_ALWAYS;
    }
    FIL &f = _files[slot];
    if (f_open(&f, path, mode) != FR_OK) {
        return false;
    }
    bool ok = true;
    if (truncate && !create) {
        ok = f_truncate(&f) == FR_OK;
    }
    if (ok && (flags & NP_Filesystem::FS_APPEND) != 0) {
        ok = f_lseek(&f, f_size(&f)) == FR_OK;
    }
    if (!ok) {
        f_close(&f);
    }
    return ok;
}

int32_t NP_FS_FatFs::read(int slot, void *buf, uint32_t len)
{
    UINT n = 0;
    return f_read(&_files[slot], buf, len, &n) == FR_OK ? int32_t(n) : -1;
}

int32_t NP_FS_FatFs::write(int slot, const void *buf, uint32_t len)
{
    UINT n = 0;
    return f_write(&_files[slot], buf, len, &n) == FR_OK ? int32_t(n) : -1;
}

bool NP_FS_FatFs::stat(const char *path, NP_Filesystem::Info &info)
{
    if (f_stat(path, &_info) != FR_OK) {
        return false;
    }
    info.is_dir = (_info.fattrib & AM_DIR) != 0;
    info.size = _info.fsize;
    return true;
}

int NP_FS_FatFs::list(const char *dir, NP_Filesystem::ListFn fn, void *arg)
{
    if (f_opendir(&_dir, dir) != FR_OK) {
        return -1;
    }
    int n = 0;
    for (;;) {
        if (f_readdir(&_dir, &_info) != FR_OK) {
            n = -1;
            break;
        }
        if (_info.fname[0] == 0) {
            break;
        }
        const NP_Filesystem::Info info { (_info.fattrib & AM_DIR) != 0, uint64_t(_info.fsize) };
        fn(_info.fname, info, arg);
        n++;
    }
    f_closedir(&_dir);
    return n;
}

bool NP_FS_FatFs::space(uint64_t &total, uint64_t &free)
{
    DWORD clusters = 0;
    FATFS *fs = nullptr;
    if (f_getfree("", &clusters, &fs) != FR_OK) {
        return false;
    }
    const uint64_t cluster_bytes = uint64_t(fs->csize) * NP_HAL::BlockDevice::SECTOR_SIZE;
    total = uint64_t(fs->n_fatent - 2U) * cluster_bytes;
    free = uint64_t(clusters) * cluster_bytes;
    return true;
}

bool np_fs_fatfs_format(char *status, size_t status_len)
{
    NP_HAL::BlockDevice *c = card();
    if (c == nullptr || !c->present()) {
        snprintf(status, status_len, "no SD card");
        return false;
    }
    if (!c->ready() && !c->init()) {
        snprintf(status, status_len, "SD card: %s", c->info());
        return false;
    }
    // FAT for small cards, FAT32 / exFAT for big ones, the type FatFs picks
    // for the size. A card gets a partition table (as SD cards are sold);
    // a SITL image is one bare volume, which loop mounts open directly.
    static uint8_t work[4 * NP_HAL::BlockDevice::SECTOR_SIZE];
#if CONFIG_HAL_BOARD == HAL_BOARD_SITL
    // --sd-format=fat|fat32|exfat picks the type of a new image (tests)
    BYTE fmt = FM_ANY;
    const char *want = NP_HAL::get_HAL().util->get_option("sd-format");
    if (want != nullptr) {
        fmt = strcmp(want, "fat") == 0 ? FM_FAT : strcmp(want, "fat32") == 0 ? FM_FAT32
              : strcmp(want, "exfat") == 0 ? FM_EXFAT : FM_ANY;
    }
    const MKFS_PARM opt { BYTE(fmt | FM_SFD), 0, 0, 0, 0 };
#else
    const MKFS_PARM opt { FM_ANY, 0, 0, 0, 0 };
#endif
    const FRESULT r = f_mkfs("", &opt, work, sizeof(work));
    if (r != FR_OK) {
        snprintf(status, status_len, "format failed (FatFs error %d)", int(r));
        return false;
    }
    return true;
}
