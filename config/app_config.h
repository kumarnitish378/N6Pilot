/*
 * app_config.h - all build-time switches for the STM32N6 vision app.
 *
 * Every hardware-dependent block (camera, display, NPU) sits behind a macro so
 * the same application code runs on a PC (host build) and on the STM32N6570-DK.
 * Override any value from the build system, e.g.  -DNN_BACKEND=NN_BACKEND_NPU
 */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* ------------------------------------------------------------------------- */
/* Frame source: where input images come from                                 */
/* ------------------------------------------------------------------------- */
#define FRAME_SRC_CAMERA   0   /* MIPI CSI-2 camera + ISP/DCMIPP (board only)  */
#define FRAME_SRC_UDP      1   /* frames streamed from a PC over UDP           */
#ifndef FRAME_SOURCE
#define FRAME_SOURCE       FRAME_SRC_UDP
#endif

/* ------------------------------------------------------------------------- */
/* Display sink: where the annotated output image goes                        */
/* ------------------------------------------------------------------------- */
#define DISPLAY_NONE       0   /* no output image (results only)               */
#define DISPLAY_UDP        1   /* RGB565 framebuffer streamed to a PC viewer   */
#define DISPLAY_LCD        2   /* 800x480 LCD via LTDC (board only)            */
#ifndef DISPLAY_SINK
#define DISPLAY_SINK       DISPLAY_UDP
#endif

/* ------------------------------------------------------------------------- */
/* Neural-network backend                                                     */
/* ------------------------------------------------------------------------- */
#define NN_BACKEND_STUB     0  /* fake detector, no model needed               */
#define NN_BACKEND_HOST_REF 1  /* reference model on the PC (TODO)             */
#define NN_BACKEND_NPU      2  /* Neural-ART NPU via ST Edge AI (board only)   */
#ifndef NN_BACKEND
#define NN_BACKEND          NN_BACKEND_STUB
#endif

/* ------------------------------------------------------------------------- */
/* Sanity checks: block combinations that cannot work on the chosen target    */
/* ------------------------------------------------------------------------- */
#if defined(APP_HOST_BUILD)
  #if FRAME_SOURCE == FRAME_SRC_CAMERA
    #error "FRAME_SOURCE=FRAME_SRC_CAMERA needs the STM32N6 board build"
  #endif
  #if DISPLAY_SINK == DISPLAY_LCD
    #error "DISPLAY_SINK=DISPLAY_LCD needs the STM32N6 board build"
  #endif
  #if NN_BACKEND == NN_BACKEND_NPU
    #error "NN_BACKEND=NN_BACKEND_NPU needs the STM32N6 board build"
  #endif
#endif

/* ------------------------------------------------------------------------- */
/* Geometry                                                                   */
/* ------------------------------------------------------------------------- */
#define FRAME_MAX_W        640
#define FRAME_MAX_H        480
#define FRAME_MAX_BYTES    (FRAME_MAX_W * FRAME_MAX_H * 3)

#define NN_IN_W            224     /* model input size - match your model     */
#define NN_IN_H            224
#define NN_IN_C            3
#define NN_OUT_MAX         8192    /* max floats produced by nn_run()         */

#define DISPLAY_W          800     /* STM32N6570-DK LCD resolution            */
#define DISPLAY_H          480

#define MAX_DETECTIONS     32
#define SCORE_THRESHOLD    0.30f

/* ------------------------------------------------------------------------- */
/* Network (used by FRAME_SRC_UDP and DISPLAY_UDP)                            */
/* ------------------------------------------------------------------------- */
#define UDP_FRAME_PORT     5000    /* app listens here for frames             */
#ifndef UDP_DISPLAY_HOST
#define UDP_DISPLAY_HOST   "127.0.0.1"  /* PC running display_viewer.py       */
#endif
#define UDP_DISPLAY_PORT   5001
#define FRAME_TIMEOUT_MS   1000

/* ------------------------------------------------------------------------- */
/* Run control                                                                */
/* ------------------------------------------------------------------------- */
#ifndef APP_MAX_FRAMES
#define APP_MAX_FRAMES     0       /* 0 = run forever                         */
#endif
#define APP_STATS_EVERY    30      /* print timing every N frames             */

#endif /* APP_CONFIG_H */
