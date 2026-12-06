# encoding: utf-8
"""
Optional features, turned on/off at configure time:

    ./waf configure --board sitl --disable-npu-stub
    ./waf configure --board N6570-DK --enable-camera-testpattern

Each feature maps to a C++ define (1 = enabled, 0 = disabled). Features not
given on the command line keep the default from the library's *_config.h.
"""


class Feature:
    def __init__(self, category, label, define, description):
        self.category = category
        self.label = label            # used as --enable-<label> / --disable-<label>
        self.define = define
        self.description = description


BUILD_OPTIONS = [
    Feature('Camera', 'camera-udp', 'NP_CAMERA_UDP_ENABLED', 'Camera frames streamed over UDP (SITL / Ethernet)'),
    Feature('Camera', 'camera-testpattern', 'NP_CAMERA_TESTPATTERN_ENABLED', 'Built-in moving test pattern camera'),
    Feature('Camera', 'camera-dcmipp', 'NP_CAMERA_DCMIPP_ENABLED', 'MIPI CSI-2 camera via DCMIPP (STM32N6)'),
    Feature('Display', 'display-udp', 'NP_DISPLAY_UDP_ENABLED', 'Display framebuffer streamed over UDP'),
    Feature('Display', 'display-ltdc', 'NP_DISPLAY_LTDC_ENABLED', 'LCD via LTDC (STM32N6)'),
    Feature('NPU', 'npu-sitl', 'NP_NPU_SITL_ENABLED', 'NPU emulated by Tools/vision/nn_server.py'),
    Feature('NPU', 'npu-stub', 'NP_NPU_STUB_ENABLED', 'Stub NPU (brightest-cell detector, no model)'),
    Feature('NPU', 'npu-neuralart', 'NP_NPU_NEURALART_ENABLED', 'Neural-ART NPU (STM32N6)'),
    Feature('Video', 'venc', 'NP_VENC_ENABLED', 'H.264 hardware encoder (STM32N6 VENC, needs Tools/scripts/get_venc.py)'),
    Feature('Video', 'swh264', 'NP_SWH264_ENABLED', 'H.264 software encoder for SITL (minih264, needs Tools/scripts/get_minih264.py)'),
    Feature('Telemetry', 'mavlink', 'HAL_GCS_ENABLED', 'MAVLink telemetry (heartbeat + detections)'),
    Feature('Telemetry', 'dronecan', 'HAL_ENABLE_DRONECAN_DRIVERS', 'DroneCAN node'),
]


def add_options(group):
    for f in BUILD_OPTIONS:
        group.add_option('--enable-' + f.label, action='store_true', default=False,
                         help='enable: ' + f.description)
        group.add_option('--disable-' + f.label, action='store_true', default=False,
                         help='disable: ' + f.description)


def configure(cfg):
    """Turn --enable/--disable options into defines."""
    for f in BUILD_OPTIONS:
        opt = f.label.replace('-', '_')
        enable = getattr(cfg.options, 'enable_' + opt)
        disable = getattr(cfg.options, 'disable_' + opt)
        if enable and disable:
            cfg.fatal('both --enable-%s and --disable-%s given' % (f.label, f.label))
        if enable or disable:
            # command line wins over hwdef / earlier defines
            cfg.env.DEFINES = [d for d in cfg.env.DEFINES if d.split('=', 1)[0] != f.define]
            cfg.env.append_value('DEFINES', '%s=%d' % (f.define, 1 if enable else 0))
            cfg.msg('Feature ' + f.label, 'enabled' if enable else 'disabled',
                    color='GREEN' if enable else 'YELLOW')
