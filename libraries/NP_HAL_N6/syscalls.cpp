// SPDX-License-Identifier: GPL-3.0-or-later
/*
  newlib system calls for bare metal: stdout/stderr go to the HAL console,
  there is no file system, exit() stops in the debugger.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include <errno.h>
#include <stddef.h>
#include <sys/stat.h>

extern "C" {

int _write(int fd, const char *buf, int len)
{
    if (fd != 1 && fd != 2) {
        errno = EBADF;
        return -1;
    }
    NP_HAL::get_HAL().console->write(reinterpret_cast<const uint8_t *>(buf), size_t(len));
    return len;
}

// heap for newlib internals, between __heap_start__ and __heap_end__ (linker script)
void *_sbrk(ptrdiff_t incr)
{
    extern uint8_t __heap_start__[], __heap_end__[];
    static uint8_t *brk = __heap_start__;
    if (incr > __heap_end__ - brk || incr < __heap_start__ - brk) {
        errno = ENOMEM;
        return reinterpret_cast<void *>(-1);
    }
    uint8_t *prev = brk;
    brk += incr;
    return prev;
}

int _read(int, char *, int) { errno = EBADF; return -1; }
int _close(int) { errno = EBADF; return -1; }
int _lseek(int, int, int) { errno = ESPIPE; return -1; }
int _fstat(int, struct stat *st) { st->st_mode = S_IFCHR; return 0; }
int _isatty(int fd) { return fd <= 2; }
int _getpid() { return 1; }
int _kill(int, int) { errno = EINVAL; return -1; }

void _exit(int status)
{
    NP_HAL::panic("exit(%d)", status);
}

}

#endif
