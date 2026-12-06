// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Files on the SD card.

    STM32N6   FAT12/16/32 or exFAT on the microSD card (FatFs, hal.sdcard)
    SITL      a folder on the PC, --sd-dir=PATH (default ./sdcard), or a
              disk image through the same FatFs code as the board,
              --sd-image=FILE (see NP_HAL_SITL/SDCard.h)

      NP_Filesystem &fs = NP_Filesystem::get();
      if (fs.mount()) {
          fs.mkdir("/faces");
          fs.write_file("/faces/db.bin", data, len);       // all or nothing
          int fd = fs.open("/log.txt", NP_Filesystem::FS_WRITE | NP_Filesystem::FS_CREATE |
                                       NP_Filesystem::FS_APPEND);
          fs.write(fd, "hello\n", 6);
          fs.close(fd);
      }

  Paths use '/', relative to the card's root ("/a/b" and "a/b" are the same
  file); ".." is refused. Names are UTF-8, long names are fine.

  Every call is safe from any thread (one lock), and blocks for the card's
  I/O: keep file access out of time-critical loops, or give it a thread.
  Data reaches the card on sync() / close(); a power cut can lose what was
  written since. write_file() replaces a file only once the new content is
  complete, so a reader sees the old or the new file, never a torn one.
 */
#pragma once

#include <NP_HAL/NP_HAL.h>

class NP_FS_Backend;

class NP_Filesystem {
public:
    static NP_Filesystem &get();

    // open() flags
    static constexpr uint8_t FS_READ = 1U << 0;
    static constexpr uint8_t FS_WRITE = 1U << 1;
    static constexpr uint8_t FS_CREATE = 1U << 2;     // create if missing
    static constexpr uint8_t FS_TRUNCATE = 1U << 3;   // empty the file
    static constexpr uint8_t FS_APPEND = 1U << 4;     // start at the end

    static constexpr uint8_t MAX_OPEN = 6;            // files open at once
    static constexpr uint32_t MAX_PATH = 128;          // bytes, with the terminator

    struct Info {
        bool is_dir;
        uint64_t size;
    };
    typedef void (*ListFn)(const char *name, const Info &info, void *arg);

    // mounts the card (or the SITL folder / image); true when mounted. Cheap
    // when already mounted. A card with no filesystem is not formatted
    // (except a new, blank SITL image): see format().
    bool mount();
    void unmount();                     // closes every file
    bool mounted() const { return _backend != nullptr; }
    // what is mounted ("FAT32, 29.7 GiB on SD card ...") or why mount() failed
    const char *status() const { return _status; }

    // ERASES the card: a new FAT / exFAT filesystem on hal.sdcard, then mounts it
    bool format();

    // file descriptors: >= 0, or -1 on failure
    int open(const char *path, uint8_t flags);
    int32_t read(int fd, void *buf, uint32_t len);          // bytes read, 0 at the end, -1 on error
    int32_t write(int fd, const void *buf, uint32_t len);   // bytes written, -1 on error
    bool seek(int fd, uint64_t pos);
    uint64_t tell(int fd);
    uint64_t size(int fd);
    bool sync(int fd);                  // written data onto the card
    bool close(int fd);

    bool stat(const char *path, Info &info);
    bool exists(const char *path);
    bool mkdir(const char *path);       // with missing parents; true if it already is a folder
    bool remove(const char *path);      // file or empty folder
    bool rename(const char *from, const char *to);   // fails if `to` exists
    int list(const char *dir, ListFn fn, void *arg); // entries listed, -1 on error
    bool space(uint64_t &total_bytes, uint64_t &free_bytes);

    // whole files: bytes read (at most max) or -1; write_file is all or nothing
    int32_t read_file(const char *path, void *buf, uint32_t max);
    bool write_file(const char *path, const void *data, uint32_t len);

private:
    bool mount_locked();
    bool fd_ok(int fd) const;
    static bool clean_path(const char *in, char *out);

    NP_HAL::Semaphore _sem;
    NP_FS_Backend *_backend;
    bool _open[MAX_OPEN];
    char _status[96];
};
