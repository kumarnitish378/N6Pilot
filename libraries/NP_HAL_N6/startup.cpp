// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Reset handler and vector table for STM32N6 (Cortex-M55), in C++ - no
  vendor assembly startup file. Memory layout comes from the linker script
  (libraries/NP_HAL_N6/hwdef/common/n6_fsbl_ram.ld).
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6

#include <stm32n6xx.h>
#include "n6_regs.h"

#define ARRAY_SIZE_LOCAL(a) (sizeof(a) / sizeof((a)[0]))

extern "C" {

// linker script symbols
extern uint32_t __stack_top__;
extern uint32_t __data_load__, __data_start__, __data_end__;
extern uint32_t __bss_start__, __bss_end__;
extern void (*__preinit_array_start)(void);
extern void (*__preinit_array_end)(void);
extern void (*__init_array_start)(void);
extern void (*__init_array_end)(void);

int main(int argc, char * const argv[]);
void Reset_Handler(void);
void Default_Handler(void);
void Irq_Dispatch(void);
void HardFault_Handler(void);

}

void Default_Handler(void)
{
    for (;;) {
        __BKPT(1);
    }
}

void HardFault_Handler(void)
{
    for (;;) {
        __BKPT(2);
    }
}

void Reset_Handler(void)
{
    // the boot ROM may leave interrupts enabled and the MSP limit set
    __disable_irq();
    __set_MSPLIM(0);

    // variables live in AXISRAM1: make sure it is clocked (stack is in AXISRAM2)
    RCC->MEMENSR = RCC_MEMENSR_AXISRAM1ENS_Msk | RCC_MEMENSR_AXISRAM2ENS_Msk;
    (void)RCC->MEMENR;
    __DSB();

    // .data from load address (no-op when loaded straight into RAM), .bss to zero
    uint32_t *src = &__data_load__;
    for (uint32_t *dst = &__data_start__; dst < &__data_end__;) {
        *dst++ = *src++;
    }
    for (uint32_t *dst = &__bss_start__; dst < &__bss_end__;) {
        *dst++ = 0;
    }

    HALN6::system_init();

    // C++ static constructors
    for (void (**f)(void) = &__preinit_array_start; f < &__preinit_array_end; f++) {
        (*f)();
    }
    for (void (**f)(void) = &__init_array_start; f < &__init_array_end; f++) {
        (*f)();
    }

    static char * const argv[] = { nullptr };
    main(0, argv);
    Default_Handler();
}

#define WEAK_HANDLER(name) void name(void) __attribute__((weak, alias("Default_Handler")))
extern "C" {
WEAK_HANDLER(NMI_Handler);
WEAK_HANDLER(MemManage_Handler);
WEAK_HANDLER(BusFault_Handler);
WEAK_HANDLER(UsageFault_Handler);
WEAK_HANDLER(SecureFault_Handler);
WEAK_HANDLER(SVC_Handler);
WEAK_HANDLER(DebugMon_Handler);
WEAK_HANDLER(PendSV_Handler);
WEAK_HANDLER(SysTick_Handler);
// device interrupts that drivers / the NPU runtime provide
WEAK_HANDLER(NPU0_IRQHandler);
WEAK_HANDLER(NPU1_IRQHandler);
WEAK_HANDLER(NPU2_IRQHandler);
WEAK_HANDLER(NPU3_IRQHandler);
WEAK_HANDLER(CACHEAXI_IRQHandler);
}

// ---- run-time interrupt dispatch ----
namespace {
struct IrqSlot {
    HALN6::IrqHandler fn;
    void *arg;
};
}
static IrqSlot irq_slots[LTDC_UP_ERR_IRQn + 1];

extern "C" void Irq_Dispatch(void)
{
    const uint32_t n = (__get_IPSR() & 0x1FFU) - 16U;
    if (n < ARRAY_SIZE_LOCAL(irq_slots) && irq_slots[n].fn != nullptr) {
        irq_slots[n].fn(irq_slots[n].arg);
        return;
    }
    Default_Handler();
}

void HALN6::irq_attach(IRQn_Type irq, IrqHandler fn, void *arg, uint32_t prio)
{
    if (int32_t(irq) < 0 || uint32_t(irq) >= ARRAY_SIZE_LOCAL(irq_slots)) {
        return;     // core exceptions have fixed handlers
    }
    NVIC_DisableIRQ(irq);
    irq_slots[irq].arg = arg;
    irq_slots[irq].fn = fn;
    __DSB();
    NVIC_SetPriority(irq, prio);
    NVIC_ClearPendingIRQ(irq);
    NVIC_EnableIRQ(irq);
}

// Core exceptions + device interrupts (device interrupts go through Irq_Dispatch)
typedef void (*vector_t)(void);
constexpr uint32_t NUM_DEVICE_IRQS = LTDC_UP_ERR_IRQn + 1;     // 195 on STM32N657

struct VectorTable {
    uint32_t *stack;
    vector_t core[15];
    vector_t irq[NUM_DEVICE_IRQS];
};

static constexpr VectorTable make_vector_table()
{
    VectorTable v {};
    v.stack = &__stack_top__;
    v.core[0] = Reset_Handler;
    v.core[1] = NMI_Handler;
    v.core[2] = HardFault_Handler;
    v.core[3] = MemManage_Handler;
    v.core[4] = BusFault_Handler;
    v.core[5] = UsageFault_Handler;
    v.core[6] = SecureFault_Handler;
    v.core[10] = SVC_Handler;
    v.core[11] = DebugMon_Handler;
    v.core[13] = PendSV_Handler;
    v.core[14] = SysTick_Handler;
    for (uint32_t i = 0; i < NUM_DEVICE_IRQS; i++) {
        v.irq[i] = Irq_Dispatch;
    }
    v.irq[NPU0_IRQn] = NPU0_IRQHandler;
    v.irq[NPU1_IRQn] = NPU1_IRQHandler;
    v.irq[NPU2_IRQn] = NPU2_IRQHandler;
    v.irq[NPU3_IRQn] = NPU3_IRQHandler;
    v.irq[CACHEAXI_IRQn] = CACHEAXI_IRQHandler;
    return v;
}

// placed first in the image by the linker script; VTOR points here
__attribute__((section(".isr_vector"), used))
constexpr VectorTable vector_table = make_vector_table();

#endif
