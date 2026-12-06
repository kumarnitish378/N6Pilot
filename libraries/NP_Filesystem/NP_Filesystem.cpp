// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_Filesystem.h"
#include "NP_FS_Backend.h"

#include <stdio.h>
#include <string.h>

NP_Filesystem &NP_Filesystem::get()
{
    static NP_Filesystem fs;
    return fs;
}

/*
  "/a//b/" -> "a/b". Refuses "..", '\\', control characters and paths that
  do not fit. "" is the root.
 */
bool NP_Filesystem::clean_path(const char *in, char *out)
{
    if (in == nullptr) {
        return false;
    }
    size_t n = 0;
    const char *p = in;
    while (*p != 0) {
        while (*p == '/') {
            p++;
        }
        if (*p == 0) {
            break;
        }
        const char *end = p;
        while (*end != 0 && *end != '/') {
            const unsigned char c = static_cast<unsigned char>(*end);
            if (c < 0x20U || c == '\\') {
                return false;
            }
            end++;
        }
        const size_t len = size_t(end - p);
        if ((len == 1 && p[0] == '.')) {
            p = end;
            continue;
        }
        if (len == 2 && p[0] == '.' && p[1] == '.') {
            return false;
        }
        if (n + (n ? 1 : 0) + len + 1 > MAX_PATH) {
            return false;
        }
        if (n != 0) {
            out[n++] = '/';
        }
        memcpy(out + n, p, len);
        n += len;
        p = end;
    }
    out[n] = 0;
    return true;
}

bool NP_Filesystem::mount_locked()
{
    if (_backend != nullptr) {
        return true;
    }
    memset(_open, 0, sizeof(_open));
    NP_HAL::BlockDevice *card = NP_HAL::get_HAL().sdcard;
    NP_FS_Backend *b = nullptr;
    if (card != nullptr && card->present()) {
        b = np_fs_fatfs();
    } else {
        b = np_fs_host();           // SITL without --sd-image; nullptr on the board
        if (b == nullptr) {
            snprintf(_status, sizeof(_status), card != nullptr ? "no SD card" : "no SD card slot");
            return false;
        }
    }
    if (!b->mount(_status, sizeof(_status))) {
        return false;
    }
    _backend = b;
    return true;
}

bool NP_Filesystem::mount()
{
    WITH_SEMAPHORE(_sem);
    return mount_locked();
}

void NP_Filesystem::unmount()
{
    WITH_SEMAPHORE(_sem);
    if (_backend == nullptr) {
        return;
    }
    for (int i = 0; i < MAX_OPEN; i++) {
        if (_open[i]) {
            _backend->close(i);
            _open[i] = false;
        }
    }
    _backend->unmount();
    _backend = nullptr;
    snprintf(_status, sizeof(_status), "not mounted");
}

bool NP_Filesystem::format()
{
    WITH_SEMAPHORE(_sem);
    unmount();
    if (!np_fs_fatfs_format(_status, sizeof(_status))) {
        return false;
    }
    return mount_locked();
}

bool NP_Filesystem::fd_ok(int fd) const
{
    return _backend != nullptr && fd >= 0 && fd < MAX_OPEN && _open[fd];
}

int NP_Filesystem::open(const char *path, uint8_t flags)
{
    WITH_SEMAPHORE(_sem);
    char p[MAX_PATH];
    if ((flags & (FS_READ | FS_WRITE)) == 0 || !clean_path(path, p) || p[0] == 0 || !mount_locked()) {
        return -1;
    }
    if ((flags & (FS_CREATE | FS_TRUNCATE | FS_APPEND)) != 0) {
        flags |= FS_WRITE;
    }
    for (int i = 0; i < MAX_OPEN; i++) {
        if (!_open[i]) {
            if (!_backend->open(i, p, flags)) {
                return -1;
            }
            _open[i] = true;
            return i;
        }
    }
    return -1;
}

int32_t NP_Filesystem::read(int fd, void *buf, uint32_t len)
{
    WITH_SEMAPHORE(_sem);
    if (!fd_ok(fd) || (buf == nullptr && len != 0) || len > 0x7FFFFFFFU) {
        return -1;
    }
    return _backend->read(fd, buf, len);
}

int32_t NP_Filesystem::write(int fd, const void *buf, uint32_t len)
{
    WITH_SEMAPHORE(_sem);
    if (!fd_ok(fd) || (buf == nullptr && len != 0) || len > 0x7FFFFFFFU) {
        return -1;
    }
    return _backend->write(fd, buf, len);
}

bool NP_Filesystem::seek(int fd, uint64_t pos)
{
    WITH_SEMAPHORE(_sem);
    return fd_ok(fd) && _backend->seek(fd, pos);
}

uint64_t NP_Filesystem::tell(int fd)
{
    WITH_SEMAPHORE(_sem);
    return fd_ok(fd) ? _backend->tell(fd) : 0;
}

uint64_t NP_Filesystem::size(int fd)
{
    WITH_SEMAPHORE(_sem);
    return fd_ok(fd) ? _backend->size(fd) : 0;
}

bool NP_Filesystem::sync(int fd)
{
    WITH_SEMAPHORE(_sem);
    return fd_ok(fd) && _backend->sync(fd);
}

bool NP_Filesystem::close(int fd)
{
    WITH_SEMAPHORE(_sem);
    if (!fd_ok(fd)) {
        return false;
    }
    _open[fd] = false;
    return _backend->close(fd);
}

bool NP_Filesystem::stat(const char *path, Info &info)
{
    WITH_SEMAPHORE(_sem);
    char p[MAX_PATH];
    if (!clean_path(path, p) || !mount_locked()) {
        return false;
    }
    if (p[0] == 0) {
        info = {true, 0};
        return true;
    }
    return _backend->stat(p, info);
}

bool NP_Filesystem::exists(const char *path)
{
    Info info;
    return stat(path, info);
}

bool NP_Filesystem::mkdir(const char *path)
{
    WITH_SEMAPHORE(_sem);
    char p[MAX_PATH];
    if (!clean_path(path, p) || !mount_locked()) {
        return false;
    }
    // each level in turn: "a", "a/b", "a/b/c"
    const size_t n = strlen(p);
    for (size_t i = 1; i <= n; i++) {
        if (p[i] != '/' && p[i] != 0) {
            continue;
        }
        const char saved = p[i];
        p[i] = 0;
        Info info;
        if (_backend->stat(p, info)) {
            if (!info.is_dir) {
                return false;
            }
        } else if (!_backend->mkdir(p)) {
            return false;
        }
        p[i] = saved;
    }
    return true;
}

bool NP_Filesystem::remove(const char *path)
{
    WITH_SEMAPHORE(_sem);
    char p[MAX_PATH];
    return clean_path(path, p) && p[0] != 0 && mount_locked() && _backend->remove(p);
}

bool NP_Filesystem::rename(const char *from, const char *to)
{
    WITH_SEMAPHORE(_sem);
    char a[MAX_PATH], b[MAX_PATH];
    Info info;
    return clean_path(from, a) && clean_path(to, b) && a[0] != 0 && b[0] != 0 && mount_locked() &&
           !_backend->stat(b, info) && _backend->rename(a, b);
}

int NP_Filesystem::list(const char *dir, ListFn fn, void *arg)
{
    WITH_SEMAPHORE(_sem);
    char p[MAX_PATH];
    if (fn == nullptr || !clean_path(dir, p) || !mount_locked()) {
        return -1;
    }
    return _backend->list(p, fn, arg);
}

bool NP_Filesystem::space(uint64_t &total_bytes, uint64_t &free_bytes)
{
    WITH_SEMAPHORE(_sem);
    return mount_locked() && _backend->space(total_bytes, free_bytes);
}

int32_t NP_Filesystem::read_file(const char *path, void *buf, uint32_t max)
{
    WITH_SEMAPHORE(_sem);
    int fd = open(path, FS_READ);
    if (fd < 0) {
        // write_file() stopped after moving the old file aside: that one is complete
        char old[MAX_PATH + 4];
        snprintf(old, sizeof(old), "%s.old", path);
        fd = open(old, FS_READ);
        if (fd < 0) {
            return -1;
        }
    }
    const int32_t n = read(fd, buf, max);
    close(fd);
    return n;
}

/*
  1. new content to "<path>.new", onto the card
  2. "<path>" -> "<path>.old", "<path>.new" -> "<path>", remove "<path>.old"
  Stopped anywhere (power cut), "<path>" or else "<path>.old" is a complete
  file, which read_file() returns.
 */
bool NP_Filesystem::write_file(const char *path, const void *data, uint32_t len)
{
    WITH_SEMAPHORE(_sem);
    char p[MAX_PATH], tmp[MAX_PATH + 4], old[MAX_PATH + 4];
    if (!clean_path(path, p) || p[0] == 0 || strlen(p) + 4 >= MAX_PATH || !mount_locked()) {
        return false;
    }
    snprintf(tmp, sizeof(tmp), "%s.new", p);
    snprintf(old, sizeof(old), "%s.old", p);
    const int fd = open(tmp, FS_WRITE | FS_CREATE | FS_TRUNCATE);
    if (fd < 0) {
        return false;
    }
    const bool ok = write(fd, data, len) == int32_t(len) && sync(fd);
    if (!close(fd) || !ok) {
        _backend->remove(tmp);
        return false;
    }
    Info info;
    if (_backend->stat(old, info) && !_backend->remove(old)) {
        return false;
    }
    const bool had_file = _backend->stat(p, info);
    if (had_file && !_backend->rename(p, old)) {
        return false;
    }
    if (!_backend->rename(tmp, p)) {
        return false;
    }
    if (had_file) {
        _backend->remove(old);
    }
    return true;
}
