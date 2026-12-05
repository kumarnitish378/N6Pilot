// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Board settings for the STM32N6 HAL. Every value here is a default that a
  board's hwdef.dat can override with "define NAME VALUE".

  The defaults are for the STM32N6570-DK. They come from the datasheets and
  have NOT yet been checked on a board; see the "verify" notes.
 */
#pragma once

// ---- clocks ----
// 0: CPU 600 MHz, buses 400 MHz (VOS low, works without any board setup)
// 1: CPU 800 MHz, buses 400 MHz (VOS high; the board's core supply must be
//    raised to the overdrive level first - verify on the board before use)
#ifndef HAL_N6_CPU_OVERDRIVE
#define HAL_N6_CPU_OVERDRIVE 0
#endif

// ---- console UART (ST-LINK virtual COM port) ----
#ifndef HAL_N6_CONSOLE_ENABLED
#define HAL_N6_CONSOLE_ENABLED 1
#endif
#ifndef HAL_N6_CONSOLE_BAUD
#define HAL_N6_CONSOLE_BAUD 115200U
#endif
// USART1: TX PE5, RX PE6, AF7 (verify against the board schematic)
#ifndef HAL_N6_CONSOLE_TX_PORT
#define HAL_N6_CONSOLE_TX_PORT GPIOE
#define HAL_N6_CONSOLE_TX_PIN  5U
#define HAL_N6_CONSOLE_RX_PORT GPIOE
#define HAL_N6_CONSOLE_RX_PIN  6U
#define HAL_N6_CONSOLE_AF      7U
#endif

// ---- NPU RAM (AXISRAM3..6, 4 x 448 KiB) ----
#ifndef HAL_N6_NPU_RAM_ENABLED
#define HAL_N6_NPU_RAM_ENABLED 1
#endif

// ---- PSRAM: AP Memory APS256XX (32 MiB, x16, 1.8 V) on XSPI1 port 1 ----
#ifndef HAL_N6_PSRAM_ENABLED
#define HAL_N6_PSRAM_ENABLED 1
#endif
#ifndef HAL_N6_PSRAM_SIZE_LOG2
#define HAL_N6_PSRAM_SIZE_LOG2 25U          // 32 MiB
#endif
// XSPI clock = HCLK / (PRESCALER + 1); 200 MHz / 2 = 100 MHz to start with
#ifndef HAL_N6_PSRAM_PRESCALER
#define HAL_N6_PSRAM_PRESCALER 1U
#endif
// mode registers (APS256XX datasheet)
#ifndef HAL_N6_PSRAM_MR0
#define HAL_N6_PSRAM_MR0 0x11U              // read latency 7, variable latency, half drive
#endif
#ifndef HAL_N6_PSRAM_MR4
#define HAL_N6_PSRAM_MR4 0x20U              // write latency 7
#endif
#ifndef HAL_N6_PSRAM_MR8
#define HAL_N6_PSRAM_MR8 0x40U              // x16 mode
#endif
// dummy cycles of a write; the read dummy cycles are found at boot
#ifndef HAL_N6_PSRAM_WRITE_DCYC
#define HAL_N6_PSRAM_WRITE_DCYC 6U
#endif
// range scanned for the read dummy cycles
#ifndef HAL_N6_PSRAM_READ_DCYC_MIN
#define HAL_N6_PSRAM_READ_DCYC_MIN 4U
#define HAL_N6_PSRAM_READ_DCYC_MAX 16U
#endif
// CS must go high every 4 us for refresh: in XSPI clocks
#ifndef HAL_N6_PSRAM_REFRESH
#define HAL_N6_PSRAM_REFRESH 320U
#endif
// pins (all AF9, very high speed): verify against the board schematic
//   PO0 NCS, PO2 DQS0, PO3 DQS1, PO4 CLK, PP0..PP15 DQ0..DQ15
#ifndef HAL_N6_PSRAM_AF
#define HAL_N6_PSRAM_AF 9U
#endif
