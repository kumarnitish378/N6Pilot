// SPDX-License-Identifier: GPL-3.0-or-later
/*
  Builds minih264 (https://github.com/lieff/minih264, CC0 1.0), the software
  H.264 encoder behind NP_VideoEncoder in SITL. The header is fetched by
  Tools/scripts/get_minih264.py; this file is compiled only with
  ./waf configure --board sitl --enable-swh264.
 */
#define MINIH264_IMPLEMENTATION
#include <minih264e.h>
