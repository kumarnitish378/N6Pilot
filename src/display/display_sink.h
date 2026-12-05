/*
 * display_sink.h - where the annotated image goes. The app always draws into
 * an RGB565 framebuffer of DISPLAY_W x DISPLAY_H; only display_present() differs.
 */
#ifndef DISPLAY_SINK_H
#define DISPLAY_SINK_H

#include <stdint.h>

int       display_init(void);
uint16_t *display_framebuffer(void);
int       display_present(uint32_t frame_id);
const char *display_name(void);

#endif /* DISPLAY_SINK_H */
