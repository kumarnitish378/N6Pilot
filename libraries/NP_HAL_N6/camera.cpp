// SPDX-License-Identifier: GPL-3.0-or-later
/*
  IMX335 + CSI-2 host + DCMIPP. See camera.h. UNTESTED on hardware.

  Register sequences follow the STM32N6 reference manual (RM0486) chapters
  on the CSI-2 host and the DCMIPP. The D-PHY set-up (test-interface writes,
  hsfreqrange / oscillator target for 1600 Mbit/s per lane) is the one the
  reference manual gives for the Synopsys D-PHY.

  No ISP library: black level and demosaic run in the DCMIPP with fixed
  settings, exposure is a simple loop on the mean brightness of the NN image
  (camera_auto_exposure), white balance is left neutral.
 */
#include "NP_HAL_N6.h"

#if CONFIG_HAL_BOARD == HAL_BOARD_N6 && HAL_N6_CAMERA_ENABLED

#include "camera.h"
#include "i2c.h"
#include "imx335_regs.h"
#include "n6_regs.h"

#include <math.h>

namespace HALN6 {

static constexpr uint32_t RIF_MASTER_DCMIPP = 9;
static constexpr uint32_t DCMIPPSEL_IC17 = 2;
static constexpr uint32_t DT_RAW10 = 0x2B;
static constexpr uint32_t CSI_DT_FORMAT_10BIT = 3;
static constexpr uint32_t PPCR_FORMAT_RGB888 = 0, PPCR_FORMAT_RGB565 = 1;
static constexpr uint32_t BAYER_RGGB = 0;
// D-PHY at 1600 Mbit/s per lane
static constexpr uint32_t PHY_HSFREQRANGE = 0x0D, PHY_OSC_TARGET = 295, PHY_CCFR = 0x28;

static I2CMaster cam_i2c;
static CameraConfig cfg;
static const char *error_msg = "not started";

static NP_HAL::BinarySemaphore nn_done;
static volatile uint8_t buf_writing, buf_ready, buf_held;
static constexpr uint8_t NONE = 0xFF;
static volatile uint32_t frames, overruns, axi_errors;

static float ae_db = 20.0f;         // total brightness setting, see apply_exposure()

static void delay_ms(uint32_t ms)
{
    NP_HAL::get_HAL().scheduler->delay(ms);
}

// ---------------------------------------------------------------- sensor ----

static bool sensor_write(uint16_t reg, uint32_t value, uint8_t bytes)
{
    const uint8_t b[3] = { uint8_t(value), uint8_t(value >> 8), uint8_t(value >> 16) };
    return cam_i2c.write_reg16(IMX335::I2C_ADDR, reg, b, bytes);      // little endian
}

static bool sensor_init()
{
    static const I2CMaster::Pins pins = HAL_N6_CAMERA_I2C_PINS;
    if (!cam_i2c.init(HAL_N6_CAMERA_I2C, pins)) {
        return false;
    }
    // power: 2.8 V off, reset, power on, release reset
    gpio_set_output(HAL_N6_CAMERA_EN_PORT, HAL_N6_CAMERA_EN_PIN, false);
    gpio_set_output(HAL_N6_CAMERA_RST_PORT, HAL_N6_CAMERA_RST_PIN, false);
    delay_ms(100);
    gpio_write(HAL_N6_CAMERA_EN_PORT, HAL_N6_CAMERA_EN_PIN, true);
    delay_ms(100);
    gpio_write(HAL_N6_CAMERA_RST_PORT, HAL_N6_CAMERA_RST_PIN, true);
    delay_ms(100);

    uint8_t id = 0xFF;
    if (!cam_i2c.read_reg16(IMX335::I2C_ADDR, IMX335::REG_ID, &id, 1)) {
        error_msg = "no answer from the IMX335 on I2C";
        return false;
    }
    for (const IMX335::RegVal &r : IMX335::init_2592x1944_raw10_2lane) {
        if (!sensor_write(r.reg, r.val, 1)) {
            error_msg = "IMX335 register write failed";
            return false;
        }
    }
    return true;
}

static bool sensor_stream(bool on)
{
    return sensor_write(IMX335::REG_MODE_SELECT, on ? 0U : 1U, 1);
}

/*
  ae_db >= 0: longest exposure (one frame) and ae_db of analog gain
  ae_db < 0:  no gain, exposure shortened by -ae_db
 */
static void apply_exposure()
{
    uint32_t gain = 0;
    uint32_t lines = IMX335::VMAX_30FPS - IMX335::SHUTTER_MIN;
    if (ae_db >= 0.0f) {
        gain = MIN_U32(uint32_t(ae_db / 0.3f), IMX335::GAIN_MAX);
    } else {
        lines = MAX_U32(uint32_t(float(lines) * powf(10.0f, ae_db / 20.0f)), 1U);
    }
    sensor_write(IMX335::REG_HOLD, 1, 1);
    sensor_write(IMX335::REG_GAIN, gain, 2);
    sensor_write(IMX335::REG_SHUTTER, IMX335::VMAX_30FPS - lines, 3);
    sensor_write(IMX335::REG_HOLD, 0, 1);
}

void camera_auto_exposure(uint8_t mean_luma)
{
    static constexpr float TARGET = 110.0f, DEADBAND_DB = 1.0f, MAX_STEP_DB = 6.0f;
    const float err_db = 20.0f * log10f(TARGET / float(MAX_U32(mean_luma, 1U)));
    if (fabsf(err_db) < DEADBAND_DB) {
        return;
    }
    // half the error per update, the sensor applies it a frame or two later
    const float step = fmaxf(fminf(err_db * 0.5f, MAX_STEP_DB), -MAX_STEP_DB);
    ae_db = fmaxf(fminf(ae_db + step, 72.0f), -40.0f);
    apply_exposure();
}

// ------------------------------------------------------------ CSI-2 host ----

// D-PHY test interface: 4-bit code MSBs, 8-bit code LSBs, then data
static void phy_write(uint32_t code_msb, uint32_t code_lsb, uint32_t value)
{
    CSI_TypeDef *c = CSI;
    c->PTCR1 = CSI_PTCR1_TWM;
    c->PTCR0 = CSI_PTCR0_TCKEN;
    c->PTCR1 = CSI_PTCR1_TWM;
    c->PTCR0 = 0;
    c->PTCR1 = 0;
    c->PTCR1 = code_msb & 0xFFU;
    c->PTCR0 = CSI_PTCR0_TCKEN;
    c->PTCR0 = 0;
    c->PTCR1 = CSI_PTCR1_TWM;
    c->PTCR0 = CSI_PTCR0_TCKEN;
    c->PTCR1 = CSI_PTCR1_TWM | (code_lsb & 0xFFU);
    c->PTCR0 = 0;
    c->PTCR1 = 0;
    c->PTCR1 = value & 0xFFU;
    c->PTCR0 = CSI_PTCR0_TCKEN;
    c->PTCR0 = 0;
}

static void csi_init()
{
    CSI_TypeDef *c = CSI;
    c->CR = 0;
    // two data lanes, logical lane 0 = physical lane 0
    c->LMCFGR = (2U << CSI_LMCFGR_LANENB_Pos) | (1U << CSI_LMCFGR_DL0MAP_Pos) | (2U << CSI_LMCFGR_DL1MAP_Pos);
    c->CR = CSI_CR_CSIEN;

    // D-PHY reset, configure, release
    c->PRCR = 0;
    c->PCR = 0;
    c->PTCR0 = CSI_PTCR0_TCKEN;
    spin_us(1000);
    c->PTCR0 = 0;
    c->PFCR = (PHY_CCFR << CSI_PFCR_CCFR_Pos) | (PHY_HSFREQRANGE << CSI_PFCR_HSFR_Pos);
    phy_write(0x00, 0x08, 0x38);
    phy_write(0x00, 0xE4, 0x11);
    phy_write(0x00, 0xE3, PHY_OSC_TARGET >> 8);
    phy_write(0x00, 0xE2, PHY_OSC_TARGET & 0xFFU);
    c->PFCR = (PHY_CCFR << CSI_PFCR_CCFR_Pos) | (PHY_HSFREQRANGE << CSI_PFCR_HSFR_Pos) | CSI_PFCR_DLD;
    c->PCR = CSI_PCR_DL0EN | CSI_PCR_DL1EN | CSI_PCR_CLEN | CSI_PCR_NPWRDOWN;
    c->PRCR = CSI_PRCR_PEN;
    c->PMCR = 0;

    // virtual channel 0: all data types, 10-bit words
    c->VC0CFGR1 = (CSI_DT_FORMAT_10BIT << CSI_VC0CFGR1_CDTFT_Pos) | CSI_VC0CFGR1_ALLDT;
}

static bool csi_start_vc0()
{
    CSI->CR |= CSI_CR_VC0START;
    for (uint32_t i = 0; i < 100; i++) {
        if ((CSI->SR0 & CSI_SR0_VC0STATEF) != 0) {
            return true;
        }
        delay_ms(1);
    }
    return false;
}

// ---------------------------------------------------------------- DCMIPP ----

struct Downsize {
    uint32_t hratio, vratio, hdiv, vdiv;
};

// ratio = 8192 * in / out, below 65536 (8x); div = (8192 * 1024 - 1) / ratio,
// the formulas of ST's camera middleware
static bool downsize(uint32_t in_w, uint32_t in_h, uint32_t out_w, uint32_t out_h, Downsize &d)
{
    if (out_w < 2 || out_h < 2 || out_w > in_w || out_h > in_h) {
        return false;
    }
    d.hratio = 8192U * in_w / out_w;
    d.vratio = 8192U * in_h / out_h;
    if (d.hratio > 65535U || d.vratio > 65535U) {
        return false;
    }
    d.hdiv = (8192U * 1024U - 1U) / d.hratio;
    d.vdiv = (8192U * 1024U - 1U) / d.vratio;
    return true;
}

static uint8_t pick_free(uint8_t a, uint8_t b)
{
    for (uint8_t i = 0; i < 3; i++) {
        if (i != a && i != b) {
            return i;
        }
    }
    return 0;
}

static void dcmipp_irq(void *)
{
    DCMIPP_TypeDef *d = DCMIPP;
    const uint32_t sr = d->CMSR2;
    d->CMFCR = sr;
    if ((sr & DCMIPP_CMSR2_P1FRAMEF) != 0) {
        // the buffer just written is the newest; the next frame goes to a free one
        buf_ready = buf_writing;
        buf_writing = pick_free(buf_ready, buf_held);
        d->P1PPM0AR1 = uint32_t(uintptr_t(cfg.display[buf_writing]));
        frames++;
    }
    if ((sr & DCMIPP_CMSR2_P2FRAMEF) != 0) {
        nn_done.signal_ISR();
    }
    if ((sr & (DCMIPP_CMSR2_P1OVRF | DCMIPP_CMSR2_P2OVRF)) != 0) {
        overruns++;
    }
    if ((sr & DCMIPP_CMSR2_ATXERRF) != 0) {
        axi_errors++;
    }
}

static bool dcmipp_init()
{
    DCMIPP_TypeDef *d = DCMIPP;
    Downsize ds1, ds2;
    if (!downsize(IMX335::WIDTH, IMX335::HEIGHT, cfg.disp_w, cfg.disp_h, ds1)) {
        error_msg = "display size not reachable by the pipe 1 downsizer";
        return false;
    }
    // pipe 2: decimate first so the downsizer stays within 8x
    uint32_t dec = 0;
    while (dec < 3U && (IMX335::WIDTH >> dec) >= 8U * cfg.nn_w) {
        dec++;
    }
    while (dec < 3U && (IMX335::HEIGHT >> dec) >= 8U * cfg.nn_h) {
        dec++;
    }
    if (!downsize(IMX335::WIDTH >> dec, IMX335::HEIGHT >> dec, cfg.nn_w, cfg.nn_h, ds2)) {
        error_msg = "NN input size not reachable by the pipe 2 decimation + downsizer";
        return false;
    }

    d->CMCR = DCMIPP_CMCR_INSEL;                    // input from the CSI-2 host

    // pipe 1: RAW10 from VC0, ISP, display output
    d->P1FSCR = (DT_RAW10 << DCMIPP_P1FSCR_DTIDA_Pos);      // DTMODE 0: DTIDA only, VC 0
    d->P1BLCCR = (HAL_N6_CAMERA_BLACK_LEVEL << DCMIPP_P1BLCCR_BLCR_Pos) |
                 (HAL_N6_CAMERA_BLACK_LEVEL << DCMIPP_P1BLCCR_BLCG_Pos) |
                 (HAL_N6_CAMERA_BLACK_LEVEL << DCMIPP_P1BLCCR_BLCB_Pos) | DCMIPP_P1BLCCR_ENABLE;
    // demosaic strengths: ST's IMX335 tuning (peak 2, lines 4, edge 6)
    d->P1DMCR = (BAYER_RGGB << DCMIPP_P1DMCR_TYPE_Pos) | (2U << DCMIPP_P1DMCR_PEAK_Pos) |
                (4U << DCMIPP_P1DMCR_LINEV_Pos) | (4U << DCMIPP_P1DMCR_LINEH_Pos) |
                (6U << DCMIPP_P1DMCR_EDGE_Pos) | DCMIPP_P1DMCR_ENABLE;
    d->P1DSRTIOR = (ds1.hratio << DCMIPP_P1DSRTIOR_HRATIO_Pos) | (ds1.vratio << DCMIPP_P1DSRTIOR_VRATIO_Pos);
    d->P1DSSZR = (uint32_t(cfg.disp_w) << DCMIPP_P1DSSZR_HSIZE_Pos) |
                 (uint32_t(cfg.disp_h) << DCMIPP_P1DSSZR_VSIZE_Pos);
    d->P1DSCR = (ds1.hdiv << DCMIPP_P1DSCR_HDIV_Pos) | (ds1.vdiv << DCMIPP_P1DSCR_VDIV_Pos) | DCMIPP_P1DSCR_ENABLE;
    d->P1PPCR = PPCR_FORMAT_RGB565 << DCMIPP_P1PPCR_FORMAT_Pos;
    d->P1PPM0PR = uint32_t(cfg.disp_w) * 2U;
    buf_writing = 0;
    buf_ready = NONE;
    buf_held = NONE;
    d->P1PPM0AR1 = uint32_t(uintptr_t(cfg.display[0]));
    d->P1FCTCR = 0;                                 // all frames, continuous

    // pipe 2: same ISP output, NN input, one snapshot per request
    d->P2FSCR = (DT_RAW10 << DCMIPP_P2FSCR_DTIDA_Pos);
    d->P2DCCR = dec != 0 ? ((dec << DCMIPP_P2DCCR_HDEC_Pos) | (dec << DCMIPP_P2DCCR_VDEC_Pos) |
                            DCMIPP_P2DCCR_ENABLE) : 0U;
    d->P2DSRTIOR = (ds2.hratio << DCMIPP_P2DSRTIOR_HRATIO_Pos) | (ds2.vratio << DCMIPP_P2DSRTIOR_VRATIO_Pos);
    d->P2DSSZR = (uint32_t(cfg.nn_w) << DCMIPP_P2DSSZR_HSIZE_Pos) |
                 (uint32_t(cfg.nn_h) << DCMIPP_P2DSSZR_VSIZE_Pos);
    d->P2DSCR = (ds2.hdiv << DCMIPP_P2DSCR_HDIV_Pos) | (ds2.vdiv << DCMIPP_P2DSCR_VDIV_Pos) | DCMIPP_P2DSCR_ENABLE;
    d->P2PPCR = (PPCR_FORMAT_RGB888 << DCMIPP_P2PPCR_FORMAT_Pos) |
                (HAL_N6_CAMERA_NN_SWAP_RB ? DCMIPP_P2PPCR_SWAPRB : 0U);
    d->P2PPM0PR = uint32_t(cfg.nn_w) * 3U;
    d->P2PPM0AR1 = uint32_t(uintptr_t(cfg.nn));
    d->P2FCTCR = DCMIPP_P2FCTCR_CPTMODE;            // snapshot

    d->CMFCR = 0xFFFFFFFFU;
    d->CMIER = DCMIPP_CMIER_P1FRAMEIE | DCMIPP_CMIER_P2FRAMEIE | DCMIPP_CMIER_P1OVRIE |
               DCMIPP_CMIER_P2OVRIE | DCMIPP_CMIER_ATXERRIE;
    irq_attach(DCMIPP_IRQn, dcmipp_irq, nullptr, 6);

    d->P1FSCR |= DCMIPP_P1FSCR_PIPEN;
    d->P2FSCR |= DCMIPP_P2FSCR_PIPEN;
    d->P1FCTCR |= DCMIPP_P1FCTCR_CPTREQ;
    return true;
}

// ------------------------------------------------------------------- API ----

bool camera_init(const CameraConfig &c)
{
    cfg = c;
    for (uint8_t i = 0; i < 3; i++) {
        if (cfg.display[i] == nullptr || (uintptr_t(cfg.display[i]) & 15U) != 0) {
            error_msg = "display buffers must be 16-byte aligned";
            return false;
        }
    }
    if (cfg.nn == nullptr || (uintptr_t(cfg.nn) & 15U) != 0 || ((cfg.nn_w * 3U) & 15U) != 0) {
        error_msg = "NN buffer and its rows must be 16-byte aligned";
        return false;
    }

    // clocks: DCMIPP 300 MHz (IC17), CSI 20 MHz (IC18)
    if (ic_clock_enable(17, 300000000U) == 0 || ic_clock_enable(18, 20000000U) == 0) {
        error_msg = "no PLL for the camera clocks";
        return false;
    }
    set_field(RCC->CCIPR1, RCC_CCIPR1_DCMIPPSEL_Msk, RCC_CCIPR1_DCMIPPSEL_Pos, DCMIPPSEL_IC17);
    RCC->APB5ENSR = RCC_APB5ENSR_DCMIPPENS_Msk | RCC_APB5ENSR_CSIENS_Msk;
    (void)RCC->APB5ENR;
    RCC->APB5RSTSR = RCC_APB5RSTSR_DCMIPPRSTS_Msk | RCC_APB5RSTSR_CSIRSTS_Msk;
    RCC->APB5RSTCR = RCC_APB5RSTCR_DCMIPPRSTC_Msk | RCC_APB5RSTCR_CSIRSTC_Msk;
    rif_master_secure(RIF_MASTER_DCMIPP);
    rif_slave_secure(2, 28);        // CSI
    rif_slave_secure(2, 29);        // DCMIPP

    // the DCMIPP writes these behind the cache: drop any cached copy now
    for (uint8_t i = 0; i < 3; i++) {
        SCB_CleanInvalidateDCache_by_Addr(cfg.display[i], int32_t(cfg.disp_w) * cfg.disp_h * 2);
    }
    SCB_CleanInvalidateDCache_by_Addr(cfg.nn, int32_t(cfg.nn_w) * cfg.nn_h * 3);

    if (!sensor_init()) {
        return false;
    }
    csi_init();
    if (!dcmipp_init()) {
        return false;
    }
    if (!csi_start_vc0()) {
        error_msg = "CSI-2 virtual channel 0 did not start";
        return false;
    }
    apply_exposure();
    if (!sensor_stream(true)) {
        error_msg = "IMX335 did not start streaming";
        return false;
    }
    error_msg = "";
    return true;
}

const char *camera_error()
{
    return error_msg;
}

bool camera_get_frame(uint32_t timeout_ms, uint8_t *&display, uint32_t &frame_id)
{
    camera_release();
    // one NN snapshot of the next frame
    nn_done.wait(0);
    DCMIPP->P2FCTCR |= DCMIPP_P2FCTCR_CPTREQ;
    if (!nn_done.wait(timeout_ms)) {
        return false;
    }
    __disable_irq();
    const uint8_t r = buf_ready;
    buf_held = r;
    const uint32_t n = frames;
    __enable_irq();
    if (r == NONE) {
        return false;
    }
    // CPU readers (software blit, AE) must not see stale cache lines
    dcache_invalidate(cfg.display[r], uint32_t(cfg.disp_w) * cfg.disp_h * 2U);
    dcache_invalidate(cfg.nn, uint32_t(cfg.nn_w) * cfg.nn_h * 3U);
    display = cfg.display[r];
    frame_id = n;
    return true;
}

void camera_release()
{
    buf_held = NONE;
}

uint32_t camera_dropped()
{
    return overruns + axi_errors;
}

} // namespace HALN6

#endif
