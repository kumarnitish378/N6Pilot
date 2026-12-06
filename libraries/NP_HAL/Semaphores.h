// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Thread synchronisation, implemented by each HAL (FreeRTOS on the board,
  host threads in SITL). Objects may be static: they are usable from the
  start, before the scheduler runs.

    Semaphore        mutual exclusion between threads (recursive: the owner may take it again)
    BinarySemaphore  "something happened": one thread waits, a thread or an
                     interrupt handler signals

      NP_HAL::Semaphore sem;
      {
          WITH_SEMAPHORE(sem);
          ...shared data...
      }
 */
#pragma once

#include <stdint.h>

namespace NP_HAL {

// opaque storage for the HAL's object (static_assert'ed in each HAL)
static constexpr uint32_t SEMAPHORE_STORAGE = 160;

class Semaphore {
public:
    Semaphore();
    ~Semaphore();
    Semaphore(const Semaphore &) = delete;
    Semaphore &operator=(const Semaphore &) = delete;

    bool take(uint32_t timeout_ms);     // false on timeout
    void take_blocking();
    bool take_nonblocking() { return take(0); }
    void give();

private:
    alignas(8) uint8_t _storage[SEMAPHORE_STORAGE];
};

class BinarySemaphore {
public:
    explicit BinarySemaphore(bool initial_state = false);
    ~BinarySemaphore();
    BinarySemaphore(const BinarySemaphore &) = delete;
    BinarySemaphore &operator=(const BinarySemaphore &) = delete;

    bool wait(uint32_t timeout_ms);     // true if signalled, clears the signal
    void wait_blocking();
    void signal();
    void signal_ISR();                  // from an interrupt handler

private:
    alignas(8) uint8_t _storage[SEMAPHORE_STORAGE];
};

class WithSemaphore {
public:
    explicit WithSemaphore(Semaphore &sem) : _sem(sem) { _sem.take_blocking(); }
    ~WithSemaphore() { _sem.give(); }
    WithSemaphore(const WithSemaphore &) = delete;
    WithSemaphore &operator=(const WithSemaphore &) = delete;
private:
    Semaphore &_sem;
};

} // namespace NP_HAL

#define NP_HAL_CONCAT2(a, b) a##b
#define NP_HAL_CONCAT(a, b) NP_HAL_CONCAT2(a, b)
#define WITH_SEMAPHORE(sem) NP_HAL::WithSemaphore NP_HAL_CONCAT(_with_sem_, __LINE__)(sem)
