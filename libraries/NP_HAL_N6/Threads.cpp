// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Threads and semaphores on FreeRTOS.

  Before the scheduler starts (boot, C++ constructors, HAL_N6::run up to
  start_scheduler()) there is only one thread: semaphores are not used then,
  delays busy-wait.

  Creating a FreeRTOS object before the scheduler starts leaves interrupts of
  priority >= HAL_N6_IRQ_PRIO_RTOS_MAX masked (BASEPRI) until it starts; the
  boot code does not need them.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include "n6_regs.h"
#include <FreeRTOS.h>
#include <task.h>
#include <semphr.h>

using namespace HALN6;

static_assert(configTICK_RATE_HZ == 1000, "the HAL passes milliseconds as ticks");

static bool scheduler_running()
{
    return xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED;
}

static bool in_isr()
{
    return __get_IPSR() != 0;
}

// ---- threads: TCBs and stacks from a static pool, never freed ----
namespace {
struct Thread {
    StaticTask_t tcb;
    NP_HAL::Scheduler::ThreadFn fn;
    void *arg;
};
}

static Thread threads[HAL_N6_MAX_THREADS];
static uint8_t n_threads;
alignas(8) static StackType_t stack_pool[HAL_N6_THREAD_STACK_POOL / sizeof(StackType_t)];
static uint32_t stack_used;         // words

static void thread_entry(void *p)
{
    Thread *t = static_cast<Thread *>(p);
    t->fn(t->arg);
    vTaskDelete(nullptr);           // returned: stop (its memory stays in the pool)
}

bool Scheduler::thread_create(ThreadFn fn, void *arg, const char *name,
                              uint32_t stack_bytes, Priority prio)
{
    const uint32_t words = (stack_bytes + 7U) / 8U * 2U;        // 8-byte aligned
    vTaskSuspendAll();
    const bool ok = n_threads < HAL_N6_MAX_THREADS && words >= configMINIMAL_STACK_SIZE &&
                    stack_used + words <= (sizeof(stack_pool) / sizeof(stack_pool[0]));
    Thread *t = nullptr;
    StackType_t *stack = nullptr;
    if (ok) {
        t = &threads[n_threads++];
        stack = &stack_pool[stack_used];
        stack_used += words;
    }
    (void)xTaskResumeAll();
    if (!ok) {
        return false;
    }
    t->fn = fn;
    t->arg = arg;
    return xTaskCreateStatic(thread_entry, name, words, t, UBaseType_t(prio), stack, &t->tcb) != nullptr;
}

void Scheduler::delay(uint32_t ms)
{
    if (!scheduler_running() || in_isr()) {
        delay_microseconds(ms * 1000U);
        return;
    }
    if (ms == 0) {
        taskYIELD();
        return;
    }
    vTaskDelay(TickType_t(ms) + 1U);    // the current tick is already partly over
}

void Scheduler::delay_microseconds(uint32_t us)
{
    const uint64_t end = NP_HAL::micros64() + us;
    while (NP_HAL::micros64() < end) {
    }
}

void Scheduler::start(void (*main_fn)(void *), void *arg)
{
    if (!thread_create(main_fn, arg, "main", HAL_N6_MAIN_STACK_SIZE, Priority::NORMAL)) {
        NP_HAL::panic("no memory for the main thread\n");
    }
    vTaskStartScheduler();
    NP_HAL::panic("scheduler returned\n");
}

uint32_t Scheduler::stack_pool_free() const
{
    return uint32_t((sizeof(stack_pool) / sizeof(stack_pool[0])) - stack_used) * sizeof(StackType_t);
}

// ---- Semaphore: FreeRTOS recursive mutex ----
namespace {
struct Sem {
    StaticSemaphore_t buf;
    SemaphoreHandle_t h;
};
}
static_assert(sizeof(Sem) <= NP_HAL::SEMAPHORE_STORAGE, "storage");

static Sem &sem(uint8_t *s)
{
    return *reinterpret_cast<Sem *>(s);
}

NP_HAL::Semaphore::Semaphore()
{
    Sem &s = sem(_storage);
    s.h = xSemaphoreCreateRecursiveMutexStatic(&s.buf);
}

NP_HAL::Semaphore::~Semaphore()
{
}

// not used before the scheduler runs (one thread) or in interrupt handlers
// (a console printf from a handler must not block)
bool NP_HAL::Semaphore::take(uint32_t timeout_ms)
{
    if (!scheduler_running() || in_isr()) {
        return true;
    }
    return xSemaphoreTakeRecursive(sem(_storage).h, TickType_t(timeout_ms)) == pdTRUE;
}

void NP_HAL::Semaphore::take_blocking()
{
    (void)take(portMAX_DELAY);
}

void NP_HAL::Semaphore::give()
{
    if (!scheduler_running() || in_isr()) {
        return;
    }
    (void)xSemaphoreGiveRecursive(sem(_storage).h);
}

// ---- BinarySemaphore ----
NP_HAL::BinarySemaphore::BinarySemaphore(bool initial_state)
{
    Sem &s = sem(_storage);
    s.h = xSemaphoreCreateBinaryStatic(&s.buf);
    if (initial_state) {
        (void)xSemaphoreGive(s.h);
    }
}

NP_HAL::BinarySemaphore::~BinarySemaphore()
{
}

bool NP_HAL::BinarySemaphore::wait(uint32_t timeout_ms)
{
    SemaphoreHandle_t h = sem(_storage).h;
    if (scheduler_running()) {
        return xSemaphoreTake(h, TickType_t(timeout_ms)) == pdTRUE;
    }
    // boot: poll
    const uint64_t end = NP_HAL::micros64() + uint64_t(timeout_ms) * 1000U;
    do {
        if (xSemaphoreTake(h, 0) == pdTRUE) {
            return true;
        }
    } while (NP_HAL::micros64() < end);
    return false;
}

void NP_HAL::BinarySemaphore::wait_blocking()
{
    while (!wait(portMAX_DELAY)) {
    }
}

void NP_HAL::BinarySemaphore::signal()
{
    if (in_isr()) {
        signal_ISR();
        return;
    }
    (void)xSemaphoreGive(sem(_storage).h);
}

void NP_HAL::BinarySemaphore::signal_ISR()
{
    BaseType_t woken = pdFALSE;
    (void)xSemaphoreGiveFromISR(sem(_storage).h, &woken);
    portYIELD_FROM_ISR(woken);
}

// ---- FreeRTOS hooks ----
extern "C" {

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    NP_HAL::panic("stack overflow in thread %s\n", name);
}

void vApplicationTickHook(void)
{
    (void)NP_HAL::micros64();       // the cycle counter wraps every few seconds
}

void np_freertos_assert(const char *file, int line)
{
    NP_HAL::panic("FreeRTOS assert %s:%d\n", file, line);
}

// newlib's malloc is shared by all threads
struct _reent;
void __malloc_lock(struct _reent *)
{
    vTaskSuspendAll();
}

void __malloc_unlock(struct _reent *)
{
    (void)xTaskResumeAll();
}

}

#endif
