// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Register-level helpers for the STM32N6 XSPI controllers (XSPI1 PSRAM,
  XSPI2 NOR flash): indirect commands of up to 32 data bytes, and
  memory-mapped mode. Internal to NP_HAL_N6.
 */
#pragma once

#include "n6_regs.h"

namespace HALN6 {

struct XspiCmd {
    enum Lines : uint8_t { NONE = 0, L1 = 1, L2 = 2, L4 = 3, L8 = 4, L16 = 5 };

    uint32_t instruction;
    Lines imode;
    bool idtr;
    uint8_t isize;          // instruction bytes - 1 (0: 8 bit, 1: 16 bit)
    Lines admode;
    bool addtr;
    uint8_t adsize;         // address bytes - 1 (3: 32 bit)
    Lines dmode;
    bool ddtr;
    bool dqs;
    uint8_t dummy;          // dummy cycles

    uint32_t ccr() const;
};

// Basic setup. dcr1: MTYP | DEVSIZE | CSHT fields; the controller is enabled.
void xspi_setup(XSPI_TypeDef *x, uint32_t dcr1, uint32_t prescaler, uint32_t csbound,
                uint32_t refresh, bool dhqc);
void xspi_set_prescaler(XSPI_TypeDef *x, uint32_t prescaler);

// Indirect transfers, len <= 32 bytes (fits the FIFO). len 0: command only.
bool xspi_write(XSPI_TypeDef *x, const XspiCmd &c, uint32_t addr, const uint8_t *data, uint32_t len);
bool xspi_read(XSPI_TypeDef *x, const XspiCmd &c, uint32_t addr, uint8_t *data, uint32_t len);
bool xspi_abort(XSPI_TypeDef *x);

// Memory-mapped mode; wr may be nullptr for read-only memories.
bool xspi_memory_mapped(XSPI_TypeDef *x, const XspiCmd &rd, const XspiCmd *wr);

void spin_us(uint32_t us);

// High-speed low-voltage I/O option fuses (BSEC OTP word 124). ST's board
// code clocks the octal memories at 200 MHz only when the fuse for their
// I/O supply is set, and at 50 MHz otherwise. N6Pilot only reads them:
// programming a fuse is permanent and left to the user (STM32CubeProgrammer).
static constexpr uint32_t OTP_HSLV_VDDIO3 = 1UL << 15;     // XSPI2 port: NOR flash
static constexpr uint32_t OTP_HSLV_VDDIO2 = 1UL << 16;     // XSPI1 port: PSRAM
// 1: fuse set, 0: not set, -1: could not be read
int otp_hslv(uint32_t mask);
// XSPI prescaler to use: `wanted`, slowed to 50 MHz unless the fuse is set
uint32_t xspi_prescaler_for_io(uint32_t wanted, uint32_t hslv_mask);

} // namespace HALN6
