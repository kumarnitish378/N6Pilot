// SPDX-License-Identifier: GPL-3.0-or-later
/*
  SITL threads and semaphores on the host's C++ threads. Thread priorities are
  not applied: the host OS schedules. Objects are never destroyed (threads
  may still use them while the process exits).
 */
#include "NP_HAL_SITL.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_SITL

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

using namespace HALSITL;

bool Scheduler::thread_create(ThreadFn fn, void *arg, const char *name,
                              uint32_t stack_bytes, Priority prio)
{
    (void)name;
    (void)stack_bytes;
    (void)prio;
    std::thread(fn, arg).detach();      // no exceptions: a failure aborts
    return true;
}

// ---- Semaphore: recursive mutex ----
static_assert(sizeof(std::recursive_timed_mutex) <= NP_HAL::SEMAPHORE_STORAGE, "storage");

static std::recursive_timed_mutex &mtx(uint8_t *s)
{
    return *std::launder(reinterpret_cast<std::recursive_timed_mutex *>(s));
}

NP_HAL::Semaphore::Semaphore()
{
    new (_storage) std::recursive_timed_mutex();
}

NP_HAL::Semaphore::~Semaphore()
{
}

bool NP_HAL::Semaphore::take(uint32_t timeout_ms)
{
    if (timeout_ms == 0) {
        return mtx(_storage).try_lock();
    }
    return mtx(_storage).try_lock_for(std::chrono::milliseconds(timeout_ms));
}

void NP_HAL::Semaphore::take_blocking()
{
    mtx(_storage).lock();
}

void NP_HAL::Semaphore::give()
{
    mtx(_storage).unlock();
}

// ---- BinarySemaphore: flag + condition variable ----
namespace {
struct Binary {
    std::mutex m;
    std::condition_variable cv;
    bool set;
};
}
static_assert(sizeof(Binary) <= NP_HAL::SEMAPHORE_STORAGE, "storage");

static Binary &bin(uint8_t *s)
{
    return *std::launder(reinterpret_cast<Binary *>(s));
}

NP_HAL::BinarySemaphore::BinarySemaphore(bool initial_state)
{
    Binary *b = new (_storage) Binary();
    b->set = initial_state;
}

NP_HAL::BinarySemaphore::~BinarySemaphore()
{
}

bool NP_HAL::BinarySemaphore::wait(uint32_t timeout_ms)
{
    Binary &b = bin(_storage);
    std::unique_lock<std::mutex> lock(b.m);
    if (!b.cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&b] { return b.set; })) {
        return false;
    }
    b.set = false;
    return true;
}

void NP_HAL::BinarySemaphore::wait_blocking()
{
    Binary &b = bin(_storage);
    std::unique_lock<std::mutex> lock(b.m);
    b.cv.wait(lock, [&b] { return b.set; });
    b.set = false;
}

void NP_HAL::BinarySemaphore::signal()
{
    Binary &b = bin(_storage);
    {
        std::lock_guard<std::mutex> lock(b.m);
        b.set = true;
    }
    b.cv.notify_one();
}

void NP_HAL::BinarySemaphore::signal_ISR()
{
    signal();
}

#endif
