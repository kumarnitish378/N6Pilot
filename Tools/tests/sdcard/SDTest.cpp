// SPDX-License-Identifier: GPL-3.0-or-later
/*
  SD card / NP_Filesystem test: writes, reads back and deletes files in
  /n6test, then prints "SDTEST PASS" or "SDTEST FAIL: <why>".

  SITL (exits 0 on success):
    ./build/sitl/bin/sdtest                       folder ./sdcard
    ./build/sitl/bin/sdtest --sd-image=sd.img     FAT image, through FatFs
  Board: ./waf sdtest --upload, result on the console. It only touches
  /n6test; it does not format the card.
 */
#include <NP_HAL/NP_HAL.h>
#include <NP_Filesystem/NP_Filesystem.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const NP_HAL::HAL& hal = NP_HAL::get_HAL();

static constexpr uint32_t BIG_BYTES = 1024U * 1024U;
static constexpr uint32_t CHUNK = 1000U;           // not a multiple of the sector size
static uint8_t buf[4096];

static uint8_t pattern(uint32_t i)
{
    return uint8_t((i * 2654435761U) >> 24);
}

class SDTest : public NP_HAL::HAL::Callbacks {
public:
    void setup() override;
    void loop() override { hal.scheduler->delay(1000); }

private:
    bool run();
    bool fail(const char *why)
    {
        hal.console->printf("SDTEST FAIL: %s\n", why);
        return false;
    }
    bool big_file();
    bool small_files();
};

static void print_entry(const char *name, const NP_Filesystem::Info &info, void *arg)
{
    (void)arg;
    hal.console->printf("  %-16s %s %lu\n", name, info.is_dir ? "dir " : "file", (unsigned long)info.size);
}

bool SDTest::small_files()
{
    NP_Filesystem &fs = NP_Filesystem::get();
    if (!fs.mkdir("/n6test/sub/deeper")) {
        return fail("mkdir");
    }
    static const char a[] = "first version\n";
    static const char b[] = "second, longer version of the file\n";
    char rd[64];
    if (!fs.write_file("/n6test/sub/settings.txt", a, sizeof(a) - 1)) {
        return fail("write_file");
    }
    int32_t n = fs.read_file("n6test//sub/./settings.txt", rd, sizeof(rd));
    if (n != int32_t(sizeof(a) - 1) || memcmp(rd, a, size_t(n)) != 0) {
        return fail("read_file");
    }
    if (!fs.write_file("/n6test/sub/settings.txt", b, sizeof(b) - 1)) {
        return fail("write_file (replace)");
    }
    n = fs.read_file("/n6test/sub/settings.txt", rd, sizeof(rd));
    if (n != int32_t(sizeof(b) - 1) || memcmp(rd, b, size_t(n)) != 0) {
        return fail("read_file after replace");
    }
    if (fs.exists("/n6test/sub/settings.txt.new") || fs.exists("/n6test/sub/settings.txt.old")) {
        return fail("write_file left a temporary file");
    }

    // append
    const uint8_t fl = NP_Filesystem::FS_WRITE | NP_Filesystem::FS_CREATE | NP_Filesystem::FS_APPEND;
    for (int i = 0; i < 3; i++) {
        const int fd = fs.open("/n6test/log.txt", fl);
        if (fd < 0 || fs.write(fd, "line\n", 5) != 5 || !fs.close(fd)) {
            return fail("append");
        }
    }
    NP_Filesystem::Info info;
    if (!fs.stat("/n6test/log.txt", info) || info.is_dir || info.size != 15U) {
        return fail("stat after append");
    }
    if (fs.open("/n6test/missing.txt", NP_Filesystem::FS_READ) >= 0) {
        return fail("opened a missing file");
    }
    if (fs.open("/n6test/../escape.txt", fl) >= 0) {
        return fail("accepted ..");
    }
    if (!fs.rename("/n6test/log.txt", "/n6test/sub/log2.txt") || fs.exists("/n6test/log.txt") ||
        !fs.exists("/n6test/sub/log2.txt")) {
        return fail("rename");
    }
    if (fs.rename("/n6test/sub/log2.txt", "/n6test/sub/settings.txt")) {
        return fail("rename over an existing file");
    }
    // long UTF-8 name
    if (!fs.write_file("/n6test/sub/A long file name \xC3\xA9t\xC3\xA9.bin", a, 4) ||
        fs.read_file("/n6test/sub/A long file name \xC3\xA9t\xC3\xA9.bin", rd, sizeof(rd)) != 4) {
        return fail("long file name");
    }
    hal.console->printf("/n6test/sub:\n");
    if (fs.list("/n6test/sub", print_entry, nullptr) != 4) {
        return fail("list");
    }
    return true;
}

bool SDTest::big_file()
{
    NP_Filesystem &fs = NP_Filesystem::get();
    const uint8_t fl = NP_Filesystem::FS_READ | NP_Filesystem::FS_WRITE | NP_Filesystem::FS_CREATE |
                       NP_Filesystem::FS_TRUNCATE;
    int fd = fs.open("/n6test/big.bin", fl);
    if (fd < 0) {
        return fail("open big.bin");
    }
    uint64_t t0 = NP_HAL::micros64();
    for (uint32_t pos = 0; pos < BIG_BYTES; pos += CHUNK) {
        const uint32_t n = BIG_BYTES - pos < CHUNK ? BIG_BYTES - pos : CHUNK;
        for (uint32_t i = 0; i < n; i++) {
            buf[i] = pattern(pos + i);
        }
        if (fs.write(fd, buf, n) != int32_t(n)) {
            fs.close(fd);
            return fail("write big.bin");
        }
    }
    if (!fs.close(fd)) {
        return fail("close big.bin");
    }
    const uint64_t t1 = NP_HAL::micros64();

    fd = fs.open("/n6test/big.bin", NP_Filesystem::FS_READ);
    if (fd < 0 || fs.size(fd) != BIG_BYTES) {
        return fail("size of big.bin");
    }
    for (uint32_t pos = 0; pos < BIG_BYTES; pos += sizeof(buf)) {
        const int32_t n = fs.read(fd, buf, sizeof(buf));
        if (n != int32_t(sizeof(buf))) {
            fs.close(fd);
            return fail("read big.bin");
        }
        for (int32_t i = 0; i < n; i++) {
            if (buf[i] != pattern(pos + uint32_t(i))) {
                fs.close(fd);
                return fail("big.bin content");
            }
        }
    }
    if (fs.read(fd, buf, 1) != 0) {
        return fail("read past the end");
    }
    const uint64_t t2 = NP_HAL::micros64();
    // random access
    const uint32_t at = 777777U;
    if (!fs.seek(fd, at) || fs.read(fd, buf, 10) != 10 || buf[0] != pattern(at) || buf[9] != pattern(at + 9U) ||
        fs.tell(fd) != at + 10U) {
        fs.close(fd);
        return fail("seek");
    }
    fs.close(fd);
    hal.console->printf("1 MiB: write %.2f MB/s, read %.2f MB/s\n", double(BIG_BYTES) / double(t1 - t0 + 1),
                        double(BIG_BYTES) / double(t2 - t1 + 1));
    return true;
}


struct RemoveCtx {
    NP_Filesystem *fs;
    const char *dir;
    char names[8][NP_Filesystem::MAX_PATH];
    uint32_t n;
};

static void collect(const char *name, const NP_Filesystem::Info &info, void *arg)
{
    RemoveCtx *c = static_cast<RemoveCtx *>(arg);
    if (c->n < 8U) {
        snprintf(c->names[c->n++], NP_Filesystem::MAX_PATH, "%s/%s", c->dir, name);
    }
    (void)info;
}

static void remove_tree(NP_Filesystem &fs, const char *dir)
{
    static RemoveCtx ctx[4];
    static uint32_t depth;
    if (depth >= 4U) {
        return;
    }
    RemoveCtx &c = ctx[depth++];
    c = {};
    c.fs = &fs;
    c.dir = dir;
    fs.list(dir, collect, &c);
    for (uint32_t i = 0; i < c.n; i++) {
        NP_Filesystem::Info info;
        if (fs.stat(c.names[i], info) && info.is_dir) {
            remove_tree(fs, c.names[i]);
        } else {
            fs.remove(c.names[i]);
        }
    }
    fs.remove(dir);
    depth--;
}

bool SDTest::run()
{
    NP_Filesystem &fs = NP_Filesystem::get();
    if (!fs.mount()) {
        return fail(fs.status());
    }
    hal.console->printf("mounted: %s\n", fs.status());
    remove_tree(fs, "/n6test");         // left over from an interrupted run
    if (!small_files() || !big_file()) {
        return false;
    }
    remove_tree(fs, "/n6test");
    if (fs.exists("/n6test")) {
        return fail("remove");
    }
    uint64_t total = 0, free_bytes = 0;
    if (!fs.space(total, free_bytes) || total == 0) {
        return fail("space");
    }
    fs.unmount();
    // mounts again and still has the root
    if (!fs.mount() || !fs.exists("/")) {
        return fail("mount again");
    }
    return true;
}

void SDTest::setup()
{
    hal.console->printf("N6Pilot SD card test on %s\n", HAL_BOARD_NAME);
    const bool ok = run();
    if (ok) {
        hal.console->printf("SDTEST PASS\n");
    }
#if CONFIG_HAL_BOARD == HAL_BOARD_SITL
    exit(ok ? 0 : 1);
#endif
}

static SDTest sdtest;

NP_HAL_MAIN_CALLBACKS(&sdtest);
