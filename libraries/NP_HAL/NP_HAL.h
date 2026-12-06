// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Hardware abstraction layer. Libraries and applications only talk to the
  hardware through `hal`:

      extern const NP_HAL::HAL& hal;
      hal.console->printf("...");
      hal.scheduler->delay(10);           // sleeps; other threads run
      hal.gfx->blit_scaled(src, dst);     // DMA2D on STM32N6, software on SITL
 */
#pragma once

#include <stdint.h>
#include <stddef.h>

#include "NP_HAL_Boards.h"
#include "NP_HAL_Namespace.h"
#include "NP_HAL_Macros.h"
#include "system.h"
#include "ImageView.h"
#include "Console.h"
#include "UARTDriver.h"
#include "Scheduler.h"
#include "Semaphores.h"
#include "Util.h"
#include "Network.h"
#include "CANIface.h"
#include "GFX2D.h"
#include "BlockDevice.h"
#include "HAL.h"
