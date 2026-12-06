// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Board settings for the STM32N6 HAL. Every value here is a default that a
  board's hwdef.dat can override with "define NAME VALUE".

  The defaults are for the STM32N6570-DK. Pins and memory settings match the
  board schematic and ST's board support code; none of them has been run by
  N6Pilot on a board yet.
 */
#pragma once

// ---- clocks ----
// 0 (nominal): CPU 600 MHz, AXI 400 MHz, NPU 400 MHz, NPU RAM 400 MHz
// 1 (overdrive): CPU 800 MHz, AXI 400 MHz, NPU 1000 MHz, NPU RAM 900 MHz.
//    Drives the board SMPS to its overdrive voltage first (pin below).
#ifndef HAL_N6_CPU_OVERDRIVE
#define HAL_N6_CPU_OVERDRIVE 0
#endif
// external SMPS voltage select: high = overdrive (STM32N6570-DK: PF4)
#ifndef HAL_N6_SMPS_PORT
#define HAL_N6_SMPS_PORT GPIOF
#define HAL_N6_SMPS_PIN  4U
#endif
// 1: VDDCORE from an external regulator (the DK's SMPS), so the internal
// step-down converter is switched off at boot (ST: PWR_EXTERNAL_SOURCE_SUPPLY)
#ifndef HAL_N6_VCORE_EXTERNAL
#define HAL_N6_VCORE_EXTERNAL 1
#endif

// ---- threads (FreeRTOS) ----
// stacks of all threads come from one static pool in AXISRAM1
#ifndef HAL_N6_THREAD_STACK_POOL
#define HAL_N6_THREAD_STACK_POOL (96U * 1024U)
#endif
#ifndef HAL_N6_MAIN_STACK_SIZE
#define HAL_N6_MAIN_STACK_SIZE (16U * 1024U)     // setup() / loop()
#endif
#ifndef HAL_N6_MAX_THREADS
#define HAL_N6_MAX_THREADS 16
#endif

// ---- console UART (ST-LINK virtual COM port) ----
#ifndef HAL_N6_CONSOLE_ENABLED
#define HAL_N6_CONSOLE_ENABLED 1
#endif
#ifndef HAL_N6_CONSOLE_BAUD
#define HAL_N6_CONSOLE_BAUD 115200U
#endif
// USART1: TX PE5, RX PE6, AF7
#ifndef HAL_N6_CONSOLE_TX_PORT
#define HAL_N6_CONSOLE_TX_PORT GPIOE
#define HAL_N6_CONSOLE_TX_PIN  5U
#define HAL_N6_CONSOLE_RX_PORT GPIOE
#define HAL_N6_CONSOLE_RX_PIN  6U
#define HAL_N6_CONSOLE_AF      7U
#endif

// ---- serial ports (DMA driven), hal.serial(1..) ----
// SERIAL1: USART2 on the Arduino connector, TX PD5 (D1), RX PF6 (D0), AF7.
// Telemetry to the flight controller by default (NP_SerialManager).
#ifndef HAL_N6_SERIAL1_ENABLED
#define HAL_N6_SERIAL1_ENABLED 1
#endif
#ifndef HAL_N6_SERIAL1_UART
#define HAL_N6_SERIAL1_UART      USART2
#define HAL_N6_SERIAL1_IRQ       USART2_IRQn
#define HAL_N6_SERIAL1_ENR       APB1ENSR1
#define HAL_N6_SERIAL1_ENBIT     RCC_APB1ENSR1_USART2ENS_Msk
#define HAL_N6_SERIAL1_KERNEL_HZ pclk1_hz           // USART2SEL reset value: PCLK1
#define HAL_N6_SERIAL1_REQ_RX    109U               // GPDMA1 request USART2_RX
#define HAL_N6_SERIAL1_REQ_TX    110U
#define HAL_N6_SERIAL1_TX_PORT   GPIOD
#define HAL_N6_SERIAL1_TX_PIN    5U
#define HAL_N6_SERIAL1_RX_PORT   GPIOF
#define HAL_N6_SERIAL1_RX_PIN    6U
#define HAL_N6_SERIAL1_AF        7U
#endif
// SERIAL2: none on the DK by default; define all HAL_N6_SERIAL2_* in hwdef.dat
#ifndef HAL_N6_SERIAL2_ENABLED
#define HAL_N6_SERIAL2_ENABLED 0
#endif

// ---- CAN: FDCAN1, RX PD0, TX PH2, AF6 (needs an external transceiver on the DK) ----
#ifndef HAL_N6_CAN_ENABLED
#define HAL_N6_CAN_ENABLED 1
#endif
#ifndef HAL_N6_CAN_RX_PORT
#define HAL_N6_CAN_RX_PORT GPIOD
#define HAL_N6_CAN_RX_PIN  0U
#define HAL_N6_CAN_TX_PORT GPIOH
#define HAL_N6_CAN_TX_PIN  2U
#define HAL_N6_CAN_AF      6U
#endif

// ---- Ethernet: ETH1 RGMII, Realtek RTL8211F at MDIO address 1 ----
#ifndef HAL_N6_ETH_ENABLED
#define HAL_N6_ETH_ENABLED HAL_HAVE_NETWORK
#endif
#ifndef HAL_N6_ETH_PHY_ADDR
#define HAL_N6_ETH_PHY_ADDR 1U
#endif
// locally administered MAC address; set one per board in hwdef.dat
#ifndef HAL_N6_ETH_MAC
#define HAL_N6_ETH_MAC {0x02, 0x4E, 0x36, 0x50, 0x00, 0x01}
#endif
// DHCP, or this static address when HAL_N6_ETH_DHCP is 0 (and as fallback after 10 s)
#ifndef HAL_N6_ETH_DHCP
#define HAL_N6_ETH_DHCP 1
#endif
#ifndef HAL_N6_ETH_IP
#define HAL_N6_ETH_IP      "192.168.1.60"
#define HAL_N6_ETH_NETMASK "255.255.255.0"
#define HAL_N6_ETH_GW      "192.168.1.1"
#endif

// ---- NPU RAM (AXISRAM3..6, 4 x 448 KiB) and the Neural-ART NPU ----
#ifndef HAL_N6_NPU_RAM_ENABLED
#define HAL_N6_NPU_RAM_ENABLED 1
#endif
#ifndef HAL_N6_NPU_ENABLED
#define HAL_N6_NPU_ENABLED 1
#endif

// ---- PSRAM: AP Memory APS256XX (32 MiB, x16, 1.8 V) on XSPI1 port 1 ----
// pins PO0 NCS, PO2 DQS0, PO3 DQS1, PO4 CLK, PP0..PP15 DQ0..15, AF9; VDDIO2
#ifndef HAL_N6_PSRAM_ENABLED
#define HAL_N6_PSRAM_ENABLED 1
#endif
#ifndef HAL_N6_PSRAM_SIZE_LOG2
#define HAL_N6_PSRAM_SIZE_LOG2 25U          // 32 MiB
#endif
// XSPI clock = HCLK / (PRESCALER + 1); 200 MHz / 2 = 100 MHz to start with
// (ST runs it at 200 MHz with the HSLV fuse set). Used only when the VDDIO2
// high-speed I/O fuse (OTP 124 bit 16) is set; otherwise the clock is held
// at 50 MHz, as ST's board code does. The boot report prints the clock used.
// N6Pilot never programs fuses.
#ifndef HAL_N6_PSRAM_PRESCALER
#define HAL_N6_PSRAM_PRESCALER 1U
#endif
#ifndef HAL_N6_PSRAM_MR0
#define HAL_N6_PSRAM_MR0 0x30U              // read latency 7, fixed latency, full drive
#endif
#ifndef HAL_N6_PSRAM_MR4
#define HAL_N6_PSRAM_MR4 0x20U              // write latency 7
#endif
#ifndef HAL_N6_PSRAM_MR8
#define HAL_N6_PSRAM_MR8 0x40U              // x16 mode
#endif
// dummy cycles = latency - 1; the read value is confirmed by a scan at boot
#ifndef HAL_N6_PSRAM_WRITE_DCYC
#define HAL_N6_PSRAM_WRITE_DCYC 6U
#endif
#ifndef HAL_N6_PSRAM_READ_DCYC_MIN
#define HAL_N6_PSRAM_READ_DCYC_MIN 4U
#define HAL_N6_PSRAM_READ_DCYC_MAX 16U
#endif
#ifndef HAL_N6_PSRAM_AF
#define HAL_N6_PSRAM_AF 9U
#endif

// ---- NOR flash: Macronix MX66UW1G45G (128 MiB, octal DTR) on XSPI2 port 2 ----
// pins PN0 DQS, PN1 NCS, PN2..PN5 IO0..3, PN6 CLK, PN8..PN11 IO4..7, AF9; VDDIO3
// Memory-mapped at 0x70000000; holds the NPU weights.
#ifndef HAL_N6_NOR_ENABLED
#define HAL_N6_NOR_ENABLED 1
#endif
#ifndef HAL_N6_NOR_SIZE_LOG2
#define HAL_N6_NOR_SIZE_LOG2 27U            // 128 MiB
#endif
#ifndef HAL_N6_NOR_PRESCALER
#define HAL_N6_NOR_PRESCALER 1U             // 100 MHz (ST: 200 MHz); 50 MHz without the VDDIO3 HSLV fuse
#endif
// read dummy cycles in octal DTR; the flash is set to 20 (its CR2 default)
#ifndef HAL_N6_NOR_READ_DCYC
#define HAL_N6_NOR_READ_DCYC 20U
#endif
// where the NPU weights start in the flash (offset), used for the read check
#ifndef HAL_N6_NOR_WEIGHTS_OFFSET
#define HAL_N6_NOR_WEIGHTS_OFFSET 0x00380000U
#endif
#ifndef HAL_N6_NOR_AF
#define HAL_N6_NOR_AF 9U
#endif

// ---- LCD: RK050HR18 800x480 RGB panel on LTDC (STM32N6570-DK) ----
// 23 data lines (B0 not wired), AF14; DE not used (HV sync mode)
#ifndef HAL_N6_LCD_ENABLED
#define HAL_N6_LCD_ENABLED 1
#endif
#ifndef HAL_N6_LCD_PINS
#define HAL_N6_LCD_PINS                                                         \
    { GPIOA, 0 }, { GPIOA, 1 }, { GPIOA, 2 }, { GPIOA, 7 }, { GPIOA, 8 },       \
    { GPIOA, 15 }, { GPIOB, 2 }, { GPIOB, 4 }, { GPIOB, 11 }, { GPIOB, 12 },    \
    { GPIOB, 13 }, { GPIOB, 14 }, { GPIOB, 15 }, { GPIOD, 8 }, { GPIOD, 9 },    \
    { GPIOD, 15 }, { GPIOE, 11 }, { GPIOG, 0 }, { GPIOG, 1 }, { GPIOG, 6 },     \
    { GPIOG, 8 }, { GPIOG, 11 }, { GPIOG, 12 }, { GPIOH, 3 }, { GPIOH, 4 },     \
    { GPIOH, 6 }
#define HAL_N6_LCD_AF 14U
// panel enable PG13, on/off PQ3, backlight PQ6, reset PE1 (all high = on)
#define HAL_N6_LCD_CTRL_PINS { GPIOE, 1 }, { GPIOG, 13 }, { GPIOQ, 3 }, { GPIOQ, 6 }
#endif
#ifndef HAL_N6_LCD_WIDTH
#define HAL_N6_LCD_WIDTH  800U
#define HAL_N6_LCD_HEIGHT 480U
#define HAL_N6_LCD_HSYNC  4U
#define HAL_N6_LCD_HBP    4U
#define HAL_N6_LCD_HFP    4U
#define HAL_N6_LCD_VSYNC  4U
#define HAL_N6_LCD_VBP    4U
#define HAL_N6_LCD_VFP    4U
#define HAL_N6_LCD_PCLK_HZ 25000000U
#endif

// ---- camera: IMX335 module on the CSI-2 connector (MB1854) ----
// I2C1 SCL PH9, SDA PC1 (AF4); module 2.8 V enable PC8, reset PD2 (active low)
#ifndef HAL_N6_CAMERA_ENABLED
#define HAL_N6_CAMERA_ENABLED 1
#endif
#ifndef HAL_N6_CAMERA_I2C
#define HAL_N6_CAMERA_I2C       I2C1
#define HAL_N6_CAMERA_I2C_PINS  { GPIOH, 9, GPIOC, 1, 4 }
#define HAL_N6_CAMERA_EN_PORT   GPIOC
#define HAL_N6_CAMERA_EN_PIN    8U
#define HAL_N6_CAMERA_RST_PORT  GPIOD
#define HAL_N6_CAMERA_RST_PIN   2U
#endif
// DCMIPP writes RGB888 as B,G,R unless red and blue are swapped; the NN wants R,G,B
#ifndef HAL_N6_CAMERA_NN_SWAP_RB
#define HAL_N6_CAMERA_NN_SWAP_RB 1
#endif
// raw black level of the sensor, 8-bit scale (IMX335: 50 at 10 bit)
#ifndef HAL_N6_CAMERA_BLACK_LEVEL
#define HAL_N6_CAMERA_BLACK_LEVEL 12U
#endif

// ---- microSD card: SDMMC2, 4-bit bus, AF11 (STM32N6570-DK, as ST's board code) ----
// CK PC2, CMD PC3, D0 PC4, D1 PC5, D2 PC0, D3 PE4 (VDDIO5); card detect PN12, low = card in
#ifndef HAL_N6_SDCARD_ENABLED
#define HAL_N6_SDCARD_ENABLED 1
#endif
#ifndef HAL_N6_SDCARD_PINS
#define HAL_N6_SDCARD_PINS     { GPIOC, 2 }, { GPIOC, 3 }, { GPIOC, 4 }, { GPIOC, 5 }, { GPIOC, 0 }, { GPIOE, 4 }
#define HAL_N6_SDCARD_AF 11U
#define HAL_N6_SDCARD_DETECT_PORT GPION        // undefine for a slot without a switch
#define HAL_N6_SDCARD_DETECT_PIN  12U
#endif
// 1 or 4 data lines (ST's example uses 1; the slot has all 4)
#ifndef HAL_N6_SDCARD_BUS_WIDTH
#define HAL_N6_SDCARD_BUS_WIDTH 4U
#endif
// card clock after identification (default speed: at most 25 MHz)
#ifndef HAL_N6_SDCARD_CLOCK_HZ
#define HAL_N6_SDCARD_CLOCK_HZ 25000000U
#endif
