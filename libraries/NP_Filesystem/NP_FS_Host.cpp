// SPDX-License-Identifier: GPL-3.0-or-later
/*
  SITL: NP_Filesystem in a folder on the PC, --sd-dir=PATH (default
  ./sdcard, created if missing). Files put there by hand are visible to the
  application, and what it writes can be opened directly.
 */
#include "NP_FS_Backend.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_SITL

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#else
#include <unistd.h>
#endif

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

static int make_dir(const char *p)
{
#ifdef _WIN32
    return _mkdir(p);
#else
    return ::mkdir(p, 0777);
#endif
}

static bool file_sync(FILE *f)
{
    if (fflush(f) != 0) {
        return false;
    }
#ifdef _WIN32
    return _commit(_fileno(f)) == 0;
#else
    return fsync(fileno(f)) == 0;
#endif
}

class NP_FS_Host : public NP_FS_Backend {
public:
    bool mount(char *status, size_t status_len) override;
    void unmount() override {}

    bool open(int slot, const char *path, uint8_t flags) override;
    int32_t read(int slot, void *buf, uint32_t len) override;
    int32_t write(int slot, const void *buf, uint32_t len) override;
    bool seek(int slot, uint64_t pos) override { return seek64(_files[slot], pos, SEEK_SET) == 0; }
    uint64_t tell(int slot) override { return tell64(_files[slot]); }
    uint64_t size(int slot) override;
    bool sync(int slot) override { return file_sync(_files[slot]); }
    bool close(int slot) override;

    bool stat(const char *path, NP_Filesystem::Info &info) override;
    bool mkdir(const char *path) override { return make_dir(full(path, _path_a)) == 0; }
    bool remove(const char *path) override;
    bool rename(const char *from, const char *to) override
    {
        return ::rename(full(from, _path_a), full(to, _path_b)) == 0;
    }
    int list(const char *dir, NP_Filesystem::ListFn fn, void *arg) override;
    bool space(uint64_t &total, uint64_t &free) override;

private:
    // root + "/" + path
    const char *full(const char *path, char *out) const
    {
        snprintf(out, sizeof(_path_a), "%s%s%s", _root, path[0] ? "/" : "", path);
        return out;
    }
    char _root[256];
    char _path_a[1024];
    char _path_b[1024];
    FILE *_files[NP_Filesystem::MAX_OPEN];
};

static NP_FS_Host host_backend;

NP_FS_Backend *np_fs_host()
{
    return &host_backend;
}

bool NP_FS_Host::mount(char *status, size_t status_len)
{
    const char *dir = NP_HAL::get_HAL().util->get_option("sd-dir");
    if (dir == nullptr || dir[0] == 0) {
        dir = "sdcard";
    }
    size_t n = strlen(dir);
    while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == '\\')) {
        n--;
    }
    if (n >= sizeof(_root)) {
        snprintf(status, status_len, "--sd-dir: path too long");
        return false;
    }
    memcpy(_root, dir, n);
    _root[n] = 0;
    struct stat st;
    if (::stat(_root, &st) != 0 && make_dir(_root) != 0) {
        snprintf(status, status_len, "cannot create folder %s", _root);
        return false;
    }
    if (::stat(_root, &st) != 0 || (st.st_mode & S_IFDIR) == 0) {
        snprintf(status, status_len, "%s is not a folder", _root);
        return false;
    }
    snprintf(status, status_len, "folder %s (SITL; --sd-image=FILE for a FAT image)", _root);
    return true;
}

bool NP_FS_Host::open(int slot, const char *path, uint8_t flags)
{
    const char *p = full(path, _path_a);
    struct stat st;
    const bool exists = ::stat(p, &st) == 0;
    if (exists && (st.st_mode & S_IFDIR) != 0) {
        return false;
    }
    const bool writing = (flags & NP_Filesystem::FS_WRITE) != 0;
    const char *mode;
    if (!exists) {
        if ((flags & NP_Filesystem::FS_CREATE) == 0) {
            return false;
        }
        mode = "w+b";
    } else if ((flags & NP_Filesystem::FS_TRUNCATE) != 0) {
        mode = "w+b";
    } else {
        mode = writing ? "r+b" : "rb";
    }
    FILE *f = fopen(p, mode);
    if (f == nullptr) {
        return false;
    }
    if ((flags & NP_Filesystem::FS_APPEND) != 0 && seek64(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    _files[slot] = f;
    return true;
}

int32_t NP_FS_Host::read(int slot, void *buf, uint32_t len)
{
    FILE *f = _files[slot];
    // C requires a seek between a write and a read on one stream
    if (seek64(f, tell64(f), SEEK_SET) != 0) {
        return -1;
    }
    const size_t n = fread(buf, 1, len, f);
    return ferror(f) ? -1 : int32_t(n);
}

int32_t NP_FS_Host::write(int slot, const void *buf, uint32_t len)
{
    FILE *f = _files[slot];
    if (seek64(f, tell64(f), SEEK_SET) != 0) {
        return -1;
    }
    const size_t n = fwrite(buf, 1, len, f);
    return n == len ? int32_t(n) : -1;
}

uint64_t NP_FS_Host::size(int slot)
{
    FILE *f = _files[slot];
    const uint64_t pos = tell64(f);
    if (seek64(f, 0, SEEK_END) != 0) {
        return 0;
    }
    const uint64_t n = tell64(f);
    seek64(f, pos, SEEK_SET);
    return n;
}

bool NP_FS_Host::close(int slot)
{
    const bool ok = fclose(_files[slot]) == 0;
    _files[slot] = nullptr;
    return ok;
}

bool NP_FS_Host::stat(const char *path, NP_Filesystem::Info &info)
{
    struct stat st;
    if (::stat(full(path, _path_a), &st) != 0) {
        return false;
    }
    info.is_dir = (st.st_mode & S_IFDIR) != 0;
    info.size = info.is_dir ? 0 : uint64_t(st.st_size);
    return true;
}

bool NP_FS_Host::remove(const char *path)
{
    NP_Filesystem::Info info;
    if (!stat(path, info)) {
        return false;
    }
    const char *p = full(path, _path_a);
#ifdef _WIN32
    return (info.is_dir ? _rmdir(p) : ::remove(p)) == 0;
#else
    return (info.is_dir ? rmdir(p) : ::remove(p)) == 0;
#endif
}

int NP_FS_Host::list(const char *dir, NP_Filesystem::ListFn fn, void *arg)
{
    DIR *d = opendir(full(dir, _path_b));
    if (d == nullptr) {
        return -1;
    }
    int n = 0;
    while (const struct dirent *e = readdir(d)) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        char rel[512];
        snprintf(rel, sizeof(rel), "%s%s%s", dir, dir[0] ? "/" : "", e->d_name);
        NP_Filesystem::Info info {};
        if (!stat(rel, info)) {
            continue;
        }
        fn(e->d_name, info, arg);
        n++;
    }
    closedir(d);
    return n;
}

bool NP_FS_Host::space(uint64_t &total, uint64_t &free)
{
    // not the PC's disk: report a 32 GiB card, nothing used
    total = free = 32ULL << 30;
    return true;
}

#else

NP_FS_Backend *np_fs_host()
{
    return nullptr;
}

#endif
