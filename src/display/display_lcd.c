/*
 * display_lcd.c - 800x480 LCD on the STM32N6570-DK (board only).
 *
 * TODO(board): implement with the STM32CubeN6 LCD BSP:
 *   - LTDC layer pointing at a framebuffer in PSRAM or AXISRAM
 *   - double-buffering, swap on vertical blank to avoid tearing
 *   - use DMA2D (Chrom-ART) for the frame copy/convert in gfx.c
 */
#include "app_config.h"

#if DISPLAY_SINK == DISPLAY_LCD
#error "TODO(board): LCD display sink not implemented yet - use DISPLAY_SINK=DISPLAY_UDP"
#endif
