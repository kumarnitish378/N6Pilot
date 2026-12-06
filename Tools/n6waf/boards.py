# encoding: utf-8
"""
Board definitions for the N6Pilot waf build.

  sitl      - runs on the PC (Windows / Linux) with host GCC
  N6570-DK  - STM32N6570-DK, arm-none-eabi-gcc, described by
              libraries/NP_HAL_N6/hwdef/<board>/hwdef.dat
"""
import os
import re
import struct
import sys

_board_classes = {}


class BoardMeta(type):
    def __init__(cls, name, bases, dct):
        super().__init__(name, bases, dct)
        if 'abstract' not in dct:
            _board_classes[name] = cls


class Board(metaclass=BoardMeta):
    abstract = True
    hal = None

    def __init__(self, name):
        self.name = name

    def configure(self, cfg):
        env = cfg.env
        env.BOARD = self.name
        env.HAL_LIB = self.hal
        self.configure_toolchain(cfg)

        debug = cfg.options.debug
        common = [
            '-ffunction-sections', '-fdata-sections',
            '-Wall', '-Wextra', '-Wno-unused-parameter',
            '-Werror=format', '-Werror=return-type', '-Werror=implicit-fallthrough',
            '-g',
            '-O0' if debug else '-O2',
        ]
        env.append_value('CFLAGS', common + ['-std=gnu11'])
        env.append_value('CXXFLAGS', common + [
            '-std=gnu++17', '-fno-exceptions', '-fno-rtti', '-fno-threadsafe-statics',
            '-Werror=overloaded-virtual', '-Wno-missing-field-initializers',
        ])
        env.append_value('INCLUDES', [
            cfg.srcnode.find_dir('libraries').abspath(),
            # generated code lives outside the variant dir so `./waf clean` keeps it
            cfg.bldnode.make_node('generated/' + cfg.env.BOARD + '/GCS_MAVLink/include').abspath(),
        ])
        env.append_value('DEFINES', ['CONFIG_HAL_BOARD=%s' % self.hal_board_define()])
        if debug:
            env.append_value('DEFINES', 'HAL_DEBUG_BUILD=1')
        self.configure_env(cfg, env)

    def configure_toolchain(self, cfg):
        raise NotImplementedError

    def configure_env(self, cfg, env):
        pass

    def hal_board_define(self):
        raise NotImplementedError


class sitl(Board):
    """Software-in-the-loop: the full application on the PC."""
    hal = 'NP_HAL_SITL'

    def hal_board_define(self):
        return 'HAL_BOARD_SITL'

    def configure_toolchain(self, cfg):
        cfg.load('gcc gxx')
        ver = tuple(int(v) for v in cfg.env.CC_VERSION[:2])
        if ver < (11, 0):
            cfg.fatal('host GCC %s is too old (need 11+). On Windows install WinLibs '
                      '(Tools/environment_install/install-prereqs-windows.ps1) and put it first in PATH, '
                      'or set CC/CXX.' % '.'.join(cfg.env.CC_VERSION))
        cfg.msg('Host compiler', ' '.join(cfg.env.CXX) + ' ' + '.'.join(cfg.env.CC_VERSION))

    def configure_env(self, cfg, env):
        if struct.calcsize('P') == 8:
            env.append_value('DEFINES', ['CANARD_64_BIT=1'])    # libcanard memory layout
        if sys.platform.startswith('win') or env.DEST_OS == 'win32':
            env.append_value('LIB', ['ws2_32'])
            env.append_value('LINKFLAGS', ['-static'])   # no MinGW DLLs needed at run time
        else:
            env.append_value('LIB', ['m', 'pthread'])


class n6(Board):
    """STM32N6 boards. Concrete boards are created from hwdef.dat files."""
    abstract = True
    hal = 'NP_HAL_N6'
    toolchain = 'arm-none-eabi'

    def hal_board_define(self):
        return 'HAL_BOARD_N6'

    def configure_toolchain(self, cfg):
        env = cfg.env
        for var, tool in (('CC', 'gcc'), ('CXX', 'g++'), ('AR', 'ar'),
                          ('OBJCOPY', 'objcopy'), ('SIZE', 'size')):
            cfg.find_program('%s-%s' % (self.toolchain, tool), var=var)
        env.DEST_OS = 'none'      # bare metal: no host-OS link flags (e.g. --enable-auto-import on Windows)
        cfg.load('gcc gxx')
        # firmware images, whatever the host OS is
        env.cprogram_PATTERN = env.cxxprogram_PATTERN = '%s.elf'
        env.cstlib_PATTERN = env.cxxstlib_PATTERN = 'lib%s.a'
        cfg.msg('Cross compiler', ' '.join(env.CXX) + ' ' + '.'.join(env.CC_VERSION))

    def configure_env(self, cfg, env):
        hwdef = parse_hwdef(cfg, self.name)
        # -mcmse: the firmware runs in the secure state, so the device header
        # uses the secure peripheral aliases (RCC_S, GPIOx_S, ...)
        mcu_flags = ['-mcpu=cortex-m55', '-mthumb', '-mfloat-abi=hard', '-mcmse']   # +MVE (Helium) +FPU
        env.append_value('CFLAGS', mcu_flags)
        env.append_value('CXXFLAGS', mcu_flags + ['-fno-use-cxa-atexit'])
        env.append_value('DEFINES', [hwdef['MCU']] + hwdef['DEFINES'])
        env.append_value('INCLUDES', [
            cfg.srcnode.find_dir('modules/CMSIS_6/CMSIS/Core/Include').abspath(),
            cfg.srcnode.find_dir('modules/cmsis-device-n6/Include').abspath(),
        ])
        self.configure_freertos(cfg, env)
        self.configure_lwip(cfg, env)
        ldscript = cfg.srcnode.find_node('libraries/NP_HAL_N6/hwdef/common/' + hwdef['LDSCRIPT'])
        if ldscript is None:
            cfg.fatal('linker script not found: ' + hwdef['LDSCRIPT'])
        env.append_value('LINKFLAGS', mcu_flags + [
            '-T' + ldscript.abspath(),
            '-nostartfiles', '--specs=nano.specs',
            # system calls come from NP_HAL_N6/syscalls.cpp (pulled in before libc)
            '-Wl,-u,_write', '-Wl,-u,_sbrk', '-Wl,-u,_exit',
            '-u', '_printf_float',
            '-Wl,--gc-sections', '-Wl,--no-warn-rwx-segments',
            '-Wl,-Map,' + cfg.bldnode.make_node(cfg.env.BOARD + '/firmware.map').abspath(),
        ])
        env.N6_LOAD_ADDRESS = hwdef.get('LOAD_ADDRESS', '0x34180400')


    FREERTOS_PORT = 'portable/GCC/ARM_CM55_NTZ/non_secure'
    FREERTOS_FILES = ['tasks.c', 'list.c', 'queue.c', 'event_groups.c', 'stream_buffer.c',
                      FREERTOS_PORT + '/port.c', FREERTOS_PORT + '/portasm.c']

    def configure_freertos(self, cfg, env):
        """FreeRTOS kernel (MIT) from modules/FreeRTOS-Kernel; config in NP_HAL_N6/FreeRTOSConfig.h"""
        kernel = cfg.srcnode.find_dir('modules/FreeRTOS-Kernel')
        if kernel is None or kernel.find_node('tasks.c') is None:
            cfg.fatal('modules/FreeRTOS-Kernel is missing: git submodule update --init --recursive')
        env.FREERTOS_SOURCES = [kernel.find_node(f).abspath() for f in self.FREERTOS_FILES]
        env.append_value('INCLUDES', [
            kernel.find_dir('include').abspath(),
            kernel.find_dir(self.FREERTOS_PORT).abspath(),
            cfg.srcnode.find_dir('libraries/NP_HAL_N6').abspath(),     # FreeRTOSConfig.h
        ])


    LWIP_FILES = ['core/' + f for f in (
        'def.c', 'inet_chksum.c', 'init.c', 'ip.c', 'mem.c', 'memp.c', 'netif.c', 'pbuf.c',
        'stats.c', 'sys.c', 'tcp.c', 'tcp_in.c', 'tcp_out.c', 'timeouts.c', 'udp.c',
        'ipv4/acd.c', 'ipv4/dhcp.c', 'ipv4/etharp.c', 'ipv4/icmp.c', 'ipv4/igmp.c', 'ipv4/ip4.c',
        'ipv4/ip4_addr.c', 'ipv4/ip4_frag.c')] + ['netif/ethernet.c']

    def configure_lwip(self, cfg, env):
        """lwIP (BSD) from modules/lwip; options in NP_HAL_N6/lwip/lwipopts.h"""
        lwip = cfg.srcnode.find_dir('modules/lwip/src')
        if lwip is None or lwip.find_node('core/init.c') is None:
            cfg.fatal('modules/lwip is missing: git submodule update --init --recursive')
        env.LWIP_SOURCES = [lwip.find_node(f).abspath() for f in self.LWIP_FILES]
        env.append_value('INCLUDES', [
            lwip.find_dir('include').abspath(),
            cfg.srcnode.find_dir('libraries/NP_HAL_N6/lwip').abspath(),
        ])


def parse_hwdef(cfg, board):
    """hwdef.dat parser:
         MCU <device define>        e.g. MCU STM32N657xx
         LDSCRIPT <file>            linker script in hwdef/common
         LOAD_ADDRESS <hex>         where the uploader puts the image
         define <NAME> <VALUE>
         include <file>             relative to the hwdef file
    """
    path = cfg.srcnode.find_node('libraries/NP_HAL_N6/hwdef/%s/hwdef.dat' % board)
    if path is None:
        cfg.fatal('no hwdef.dat for board ' + board)
    result = {'DEFINES': []}

    def parse(fname):
        with open(fname) as f:
            for raw in f:
                line = raw.split('#', 1)[0].strip()
                if not line:
                    continue
                words = line.split(None, 2)
                key = words[0]
                if key == 'include':
                    parse(os.path.join(os.path.dirname(fname), words[1]))
                elif key == 'define':
                    result['DEFINES'].append('%s=%s' % (words[1], words[2] if len(words) > 2 else '1'))
                elif key in ('MCU', 'LDSCRIPT', 'LOAD_ADDRESS'):
                    result[key] = words[1]
                else:
                    cfg.fatal('%s: unknown hwdef keyword %r' % (fname, key))

    parse(path.abspath())
    for req in ('MCU', 'LDSCRIPT'):
        if req not in result:
            cfg.fatal('hwdef for %s is missing %s' % (board, req))
    return result


def _hwdef_boards():
    root = os.path.join(os.path.dirname(__file__), '..', '..', 'libraries', 'NP_HAL_N6', 'hwdef')
    if not os.path.isdir(root):
        return []
    return sorted(d for d in os.listdir(root)
                  if os.path.isfile(os.path.join(root, d, 'hwdef.dat')))


def get_boards_names():
    return ['sitl'] + _hwdef_boards()


def get_board(name):
    if name == 'sitl':
        return sitl(name)
    if name in _hwdef_boards():
        return n6(name)
    raise KeyError(name)
