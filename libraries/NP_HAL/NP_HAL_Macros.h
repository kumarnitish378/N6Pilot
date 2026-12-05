// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#define NP_HAL_FMT_PRINTF(a, b)  __attribute__((format(printf, a, b)))
#define NP_HAL_NORETURN          __attribute__((noreturn))
#define NP_HAL_WEAK              __attribute__((weak))

/*
  Defines main() for an application, like ArduPilot's AP_HAL_MAIN_CALLBACKS:

      PersonDetect persondetect;
      NP_HAL_MAIN_CALLBACKS(&persondetect);
 */
#define NP_HAL_MAIN_CALLBACKS(CALLBACKS)                                \
    extern "C" int main(int argc, char * const argv[]);                 \
    int main(int argc, char * const argv[]) {                           \
        hal.run(argc, argv, CALLBACKS);                                 \
        return 0;                                                       \
    }
