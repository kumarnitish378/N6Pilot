// SPDX-License-Identifier: GPL-3.0-or-later
// lwIP compiler / platform glue for N6Pilot (arm-none-eabi-gcc, newlib)
#pragma once

#include <stdint.h>
#include <stdlib.h>

#define LWIP_NO_STDINT_H            0
#define LWIP_TIMEVAL_PRIVATE        0
#define BYTE_ORDER                  LITTLE_ENDIAN
#define LWIP_RAND()                 ((u32_t)rand())

#ifdef __cplusplus
extern "C" {
#endif
void np_lwip_assert(const char *msg, const char *file, int line);
#ifdef __cplusplus
}
#endif

#define LWIP_PLATFORM_DIAG(x)       do { } while (0)
#define LWIP_PLATFORM_ASSERT(x)     np_lwip_assert((x), __FILE__, __LINE__)
