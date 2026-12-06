// SPDX-License-Identifier: GPL-3.0-or-later
// microSD card on SDMMC2 (see sdcard.cpp). Internal to NP_HAL_N6.
#pragma once

#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6 && HAL_N6_SDCARD_ENABLED

namespace HALN6 {

class SDCard : public NP_HAL::BlockDevice {
public:
    bool present() const override;
    bool init() override;
    bool ready() const override { return _ready; }
    uint32_t sector_count() const override { return _sectors; }
    bool read(uint32_t sector, uint8_t *buf, uint32_t count) override;
    bool write(uint32_t sector, const uint8_t *buf, uint32_t count) override;
    const char *info() const override { return _info; }

private:
    enum class Resp : uint8_t { NONE, R1, R1B, R1B_STOP, R2, R3, R6, R7 };

    void hw_init();
    bool cmd(uint32_t index, uint32_t arg, Resp r, uint32_t cmd_bits = 0);
    bool app_cmd(uint32_t index, uint32_t arg, Resp r);
    bool identify();
    bool transfer(uint32_t sector, uint32_t count, bool to_card);
    bool wait_transfer_state();
    bool fail(const char *what);
    static void irq(void *arg);

    bool _hw_up;
    bool _ready;
    bool _high_capacity;        // SDHC / SDXC: block addresses, else byte addresses
    uint32_t _rca;
    uint32_t _sectors;
    uint32_t _clock_hz;
    uint32_t _resp[4];
    volatile uint32_t _irq_sta;
    NP_HAL::BinarySemaphore _data_done;
    char _info[64];
};

} // namespace HALN6

#endif
