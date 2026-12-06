// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Time and threads.

  The board runs FreeRTOS, SITL runs host threads. Applications see the same
  API on both:

      static void telemetry(void *arg) { for (;;) { ...; hal.scheduler->delay(20); } }
      hal.scheduler->thread_create(telemetry, this, "telem", 4096, Priority::LOW);

  setup() and loop() run in the "main" thread at Priority::NORMAL. Threads are
  created during setup() and run until reset; there is no thread exit/join.
  Shared data needs an NP_HAL::Semaphore (Semaphores.h).
 */
#pragma once

#include <stdint.h>

class NP_HAL::Scheduler {
public:
    enum class Priority : uint8_t {
        LOW = 1,        // telemetry, logging
        NORMAL = 2,     // main thread (setup / loop)
        HIGH = 3,       // drivers that must not miss data (UART, CAN, Ethernet)
        REALTIME = 4,   // short, periodic, timing-critical work
    };
    typedef void (*ThreadFn)(void *arg);

    // sleeps (other threads run); delay(0) only yields
    virtual void delay(uint32_t ms) = 0;
    // busy-waits; for short hardware timings
    virtual void delay_microseconds(uint32_t us) = 0;

    // false if out of thread slots / stack memory
    virtual bool thread_create(ThreadFn fn, void *arg, const char *name,
                               uint32_t stack_bytes, Priority prio) = 0;
};
