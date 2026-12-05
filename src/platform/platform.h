/*
 * platform.h - tiny OS/board abstraction (time).
 * Host: src/platform/host/platform_host.c
 * Board: implement with HAL_GetTick() / a DWT cycle counter.
 */
#ifndef PLATFORM_H
#define PLATFORM_H

/* Monotonic time in milliseconds (fractional where available). */
double plat_time_ms(void);

#endif /* PLATFORM_H */
