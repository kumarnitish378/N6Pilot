// SPDX-License-Identifier: GPL-3.0-or-later
/*
  OS layer for ST's Neural-ART runtime (LL_ATON_OSAL=LL_ATON_OSAL_USER_IMPL):
  the runtime's NPU interrupt handler signals a semaphore, the thread that
  waits for the inference sleeps on it. Implemented in NP_NPU_NeuralART.cpp.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif
void np_na_osal_wait(void);
void np_na_osal_signal(void);       // from the NPU interrupt handler
#ifdef __cplusplus
}
#endif

#define LL_ATON_OSAL_INIT()
#define LL_ATON_OSAL_DEINIT()
#define LL_ATON_OSAL_WFE()           np_na_osal_wait()
#define LL_ATON_OSAL_SIGNAL_EVENT()  np_na_osal_signal()
