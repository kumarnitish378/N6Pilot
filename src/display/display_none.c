/* display_none.c - no output image; only detection results are reported. */
#include "app_config.h"

#if DISPLAY_SINK == DISPLAY_NONE

#include "display_sink.h"

static uint16_t s_fb[DISPLAY_W * DISPLAY_H];

int display_init(void)              { return 0; }
uint16_t *display_framebuffer(void) { return s_fb; }
int display_present(uint32_t id)    { (void)id; return 0; }
const char *display_name(void)      { return "none"; }

#endif /* DISPLAY_SINK == DISPLAY_NONE */
