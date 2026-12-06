/*
  Sony IMX335 start-up register values: 2592x1944, RAW10, 2-lane MIPI CSI-2,
  24 MHz INCK.

  The values come from STMicroelectronics' IMX335 component driver
  (github.com/STMicroelectronics/stm32-imx335), which is under the BSD
  3-Clause license reproduced here:

  Copyright 2022 STMicroelectronics.
  All rights reserved.

  Redistribution and use in source and binary forms, with or without
  modification, are permitted provided that the following conditions are met:

  1. Redistributions of source code must retain the above copyright notice,
  this list of conditions and the following disclaimer.

  2. Redistributions in binary form must reproduce the above copyright notice,
  this list of conditions and the following disclaimer in the documentation
  and/or other materials provided with the distribution.

  3. Neither the name of the copyright holder nor the names of its
  contributors may be used to endorse or promote products derived from this
  software without specific prior written permission.

  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
  AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
  IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
  ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
  LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
  CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
  SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
  INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
  CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
  ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
  POSSIBILITY OF SUCH DAMAGE.
 */
#pragma once

#include <stdint.h>

namespace HALN6 {
namespace IMX335 {

struct RegVal {
    uint16_t reg;
    uint8_t val;
};

static constexpr uint8_t I2C_ADDR = 0x1A;           // 7-bit (0x34 write)
static constexpr uint16_t REG_MODE_SELECT = 0x3000; // 1 standby, 0 streaming
static constexpr uint16_t REG_HOLD = 0x3001;
static constexpr uint16_t REG_VMAX = 0x3030;        // 3 bytes, little endian
static constexpr uint16_t REG_SHUTTER = 0x3058;     // 3 bytes: VMAX - exposure lines
static constexpr uint16_t REG_GAIN = 0x30E8;        // 2 bytes, 0.3 dB steps, 0..240
static constexpr uint16_t REG_ID = 0x3912;
static constexpr uint32_t WIDTH = 2592, HEIGHT = 1944;
static constexpr uint32_t VMAX_30FPS = 4500;
static constexpr uint32_t SHUTTER_MIN = 9;
static constexpr uint32_t GAIN_MAX = 240;           // 72 dB

static const RegVal init_2592x1944_raw10_2lane[] = {
    {0x3000, 0x01}, {0x3002, 0x00}, {0x300c, 0x3b}, {0x300d, 0x2a}, {0x3018, 0x04}, {0x302c, 0x3c},
    {0x302e, 0x20}, {0x3056, 0x98}, {0x3074, 0xc8}, {0x3076, 0x30}, {0x304c, 0x00}, {0x314c, 0xc6},
    {0x315a, 0x02}, {0x3168, 0xa0}, {0x316a, 0x7e}, {0x31a1, 0x00}, {0x3288, 0x21}, {0x328a, 0x02},
    {0x3414, 0x05}, {0x3416, 0x18}, {0x3648, 0x01}, {0x364a, 0x04}, {0x364c, 0x04}, {0x3678, 0x01},
    {0x367c, 0x31}, {0x367e, 0x31}, {0x3706, 0x10}, {0x3708, 0x03}, {0x3714, 0x02}, {0x3715, 0x02},
    {0x3716, 0x01}, {0x3717, 0x03}, {0x371c, 0x3d}, {0x371d, 0x3f}, {0x372c, 0x00}, {0x372d, 0x00},
    {0x372e, 0x46}, {0x372f, 0x00}, {0x3730, 0x89}, {0x3731, 0x00}, {0x3732, 0x08}, {0x3733, 0x01},
    {0x3734, 0xfe}, {0x3735, 0x05}, {0x3740, 0x02}, {0x375d, 0x00}, {0x375e, 0x00}, {0x375f, 0x11},
    {0x3760, 0x01}, {0x3768, 0x1b}, {0x3769, 0x1b}, {0x376a, 0x1b}, {0x376b, 0x1b}, {0x376c, 0x1a},
    {0x376d, 0x17}, {0x376e, 0x0f}, {0x3776, 0x00}, {0x3777, 0x00}, {0x3778, 0x46}, {0x3779, 0x00},
    {0x377a, 0x89}, {0x377b, 0x00}, {0x377c, 0x08}, {0x377d, 0x01}, {0x377e, 0x23}, {0x377f, 0x02},
    {0x3780, 0xd9}, {0x3781, 0x03}, {0x3782, 0xf5}, {0x3783, 0x06}, {0x3784, 0xa5}, {0x3788, 0x0f},
    {0x378a, 0xd9}, {0x378b, 0x03}, {0x378c, 0xeb}, {0x378d, 0x05}, {0x378e, 0x87}, {0x378f, 0x06},
    {0x3790, 0xf5}, {0x3792, 0x43}, {0x3794, 0x7a}, {0x3796, 0xa1}, {0x37b0, 0x36}, {0x3a00, 0x01},
    // 2 lanes, 10 bit
    {0x3050, 0x00}, {0x319D, 0x00}, {0x341c, 0xff}, {0x341d, 0x01}, {0x3a01, 0x01},
};

} // namespace IMX335
} // namespace HALN6
