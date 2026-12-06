// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Storage behind NP_Filesystem. Internal: NP_Filesystem checks arguments,
  cleans paths (no leading '/', "" = root) and holds the lock.
 */
#pragma once

#include "NP_Filesystem.h"

#include <stddef.h>

class NP_FS_Backend {
public:
    // status: what was mounted, or why not
    virtual bool mount(char *status, size_t status_len) = 0;
    virtual void unmount() = 0;

    // file slots 0..NP_Filesystem::MAX_OPEN-1, chosen by NP_Filesystem
    virtual bool open(int slot, const char *path, uint8_t flags) = 0;
    virtual int32_t read(int slot, void *buf, uint32_t len) = 0;
    virtual int32_t write(int slot, const void *buf, uint32_t len) = 0;
    virtual bool seek(int slot, uint64_t pos) = 0;
    virtual uint64_t tell(int slot) = 0;
    virtual uint64_t size(int slot) = 0;
    virtual bool sync(int slot) = 0;
    virtual bool close(int slot) = 0;

    virtual bool stat(const char *path, NP_Filesystem::Info &info) = 0;
    virtual bool mkdir(const char *path) = 0;           // one level
    virtual bool remove(const char *path) = 0;
    virtual bool rename(const char *from, const char *to) = 0;
    virtual int list(const char *dir, NP_Filesystem::ListFn fn, void *arg) = 0;
    virtual bool space(uint64_t &total, uint64_t &free) = 0;
};

// FatFs on hal.sdcard (NP_FS_FatFs.cpp)
NP_FS_Backend *np_fs_fatfs();
bool np_fs_fatfs_format(char *status, size_t status_len);
// a host folder (SITL only, NP_FS_Host.cpp)
NP_FS_Backend *np_fs_host();
