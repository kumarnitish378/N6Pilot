# encoding: utf-8
"""
waf helpers for N6Pilot applications.

In an application wscript:

    def build(bld):
        bld.np_stlib(name='persondetect_libs',
                     np_libraries=bld.np_common_libraries() + ['NP_Camera', ...])
        bld.np_program(program_name='persondetect', use='persondetect_libs',
                       program_groups=['bin', 'persondetect'])
"""
import os
import subprocess
import sys

from waflib import Task, Utils
from waflib.Configure import conf
from waflib.TaskGen import after_method, feature

# libraries every application gets (the HAL for the board is added automatically)
COMMON_LIBRARIES = [
    'NP_HAL',
    'NP_Common',
    'NP_Math',
    'NP_SerialManager',
    'GCS_MAVLink',
    'NP_DroneCAN',
]

# program groups: `./waf <group>` builds every program in the group
PROGRAM_GROUPS = {}


@conf
def np_common_libraries(bld):
    return list(COMMON_LIBRARIES)


@conf
def np_stlib(bld, name, np_libraries, **kw):
    libs = list(np_libraries)
    if bld.env.HAL_LIB not in libs:
        libs.append(bld.env.HAL_LIB)
    sources = []
    for lib in libs:
        node = bld.srcnode.find_dir('libraries/' + lib)
        if node is None:
            bld.fatal('library not found: libraries/' + lib)
        sources += node.ant_glob(['*.cpp', '*.c', 'utility/*.cpp'])
    if 'NP_DroneCAN' in libs and bld.env.DRONECAN_SOURCES:
        sources += [bld.root.find_node(p) for p in bld.env.DRONECAN_SOURCES]
    if 'NP_Filesystem' in libs:
        # FatFs (ChaN, BSD-style license): third-party code, built as is
        if not bld.get_tgen_by_name_safe('fatfs'):
            fatfs = bld.srcnode.find_dir('libraries/NP_Filesystem/fatfs')
            bld.stlib(source=fatfs.ant_glob('*.c'), target='fatfs', name='fatfs', cflags=['-w'])
        kw['use'] = Utils.to_list(kw.get('use', [])) + ['fatfs']
    bld.stlib(source=sources, target=name, **kw)


@conf
def np_program(bld, program_name, use, program_groups=('bin',), **kw):
    features = ['cxx', 'cxxprogram']
    if bld.env.HAL_LIB == 'NP_HAL_N6':
        features.append('n6_firmware')
    use = Utils.to_list(use)
    if bld.env.FREERTOS_SOURCES:
        if not bld.get_tgen_by_name_safe('freertos'):
            bld.stlib(source=[bld.root.find_node(p) for p in bld.env.FREERTOS_SOURCES],
                      target='freertos', name='freertos')
        use.append('freertos')
    if bld.env.LWIP_SOURCES:
        if not bld.get_tgen_by_name_safe('lwip'):
            # third-party code, built as is
            bld.stlib(source=[bld.root.find_node(p) for p in bld.env.LWIP_SOURCES],
                      target='lwip', name='lwip', cflags=['-w'])
        use.append('lwip')
    if bld.env.NPU_SOURCES:
        if not bld.get_tgen_by_name_safe('npu_runtime'):
            # ST code: built as is, its warnings are not ours to fix
            bld.stlib(source=[bld.root.find_node(p) for p in bld.env.NPU_SOURCES],
                      target='npu_runtime', name='npu_runtime', cflags=['-w'])
        use.append('npu_runtime')
    if bld.env.VENC_SOURCES:
        if not bld.get_tgen_by_name_safe('venc'):
            # VeriSilicon code: built as is (C11: it defines its own bool)
            bld.stlib(source=[bld.root.find_node(p) for p in bld.env.VENC_SOURCES],
                      target='venc', name='venc', cflags=['-w', '-std=gnu11', '-include', bld.env.VENC_PREFIX])
        use.append('venc')
    if bld.env.SWH264_SOURCES:
        if not bld.get_tgen_by_name_safe('swh264'):
            # minih264 (CC0): built as is
            bld.stlib(source=[bld.root.find_node(p) for p in bld.env.SWH264_SOURCES],
                      target='swh264', name='swh264', cflags=['-w', '-O2'])
        use.append('swh264')
    bld(features=features,
        source=bld.path.ant_glob('*.cpp'),
        target='#bin/' + program_name,     # '#': relative to build/<board>
        name=program_name,
        use=use,
        **kw)
    for g in program_groups:
        PROGRAM_GROUPS.setdefault(g, []).append(program_name)


@conf
def get_tgen_by_name_safe(bld, name):
    try:
        return bld.get_tgen_by_name(name)
    except Exception:
        return None


# ---------------------------------------------------------------------------
# Neural-ART NPU: ST's runtime and the generated network, from outside the repo

# runtime files the generated network needs (relative to <runtime>/Npu/ll_aton)
NPU_RUNTIME_FILES = [
    'll_aton.c', 'll_aton_runtime.c', 'll_aton_cipher.c', 'll_aton_util.c',
    'll_aton_lib.c', 'll_aton_lib_sw_operators.c', 'll_sw_float.c', 'll_sw_integer.c',
    'ecloader.c',
]

NPU_DEFINES = [
    'LL_ATON_PLATFORM=LL_ATON_PLAT_STM32N6',
    'LL_ATON_OSAL=LL_ATON_OSAL_USER_IMPL',      # NP_NPU/ll_aton_osal_user_impl.h
    'LL_ATON_RT_MODE=LL_ATON_RT_ASYNC',
    'LL_ATON_SW_FALLBACK',
    'LL_ATON_DBG_BUFFER_INFO_EXCLUDED=1',
]


@conf
def configure_neuralart(cfg):
    if 'NP_NPU_NEURALART_ENABLED=1' not in cfg.env.DEFINES:
        return
    if cfg.env.HAL_LIB != 'NP_HAL_N6':
        cfg.fatal('--enable-npu-neuralart needs an STM32N6 board')

    rt = cfg.options.npu_runtime
    if not rt and os.environ.get('STEDGEAI_CORE_DIR'):
        rt = os.path.join(os.environ['STEDGEAI_CORE_DIR'], 'Middlewares', 'ST', 'AI')
    if not rt or not os.path.isfile(os.path.join(rt, 'Npu', 'll_aton', 'll_aton_runtime.h')):
        cfg.fatal('Neural-ART runtime not found (%s).\n'
                  'Install ST Edge AI Core and set STEDGEAI_CORE_DIR, or give '
                  '--npu-runtime=<folder that holds Npu/ll_aton>' % rt)
    rt = os.path.abspath(rt)
    model = cfg.options.npu_model
    if not model or not os.path.isfile(os.path.join(model, 'network.c')):
        cfg.fatal('generated network not found (%s).\n'
                  'Run: python Tools/model/n6_model.py convert <model.tflite>, then give '
                  '--npu-model=<its output folder>' % model)
    model = os.path.abspath(model)

    ll = os.path.join(rt, 'Npu', 'll_aton')
    sources = [os.path.join(ll, f) for f in NPU_RUNTIME_FILES if os.path.isfile(os.path.join(ll, f))]
    sources.append(os.path.join(model, 'network.c'))
    cfg.env.NPU_SOURCES = sources
    cfg.env.append_value('INCLUDES', [ll, os.path.join(rt, 'Npu', 'Devices', 'STM32N6xx'),
                                      os.path.join(rt, 'Inc'), model,
                                      cfg.srcnode.find_dir('libraries/NP_NPU').abspath()])
    cfg.env.append_value('DEFINES', NPU_DEFINES)

    # software kernels for layers the NPU cannot run (only linked if used)
    lib = os.path.join(rt, 'Lib', 'GCC', 'ARMCortexM55')
    archives = sorted(f for f in (os.listdir(lib) if os.path.isdir(lib) else [])
                      if f.startswith('NetworkRuntime') and f.endswith('_CM55_GCC.a'))
    if archives:
        cfg.env.append_value('LDFLAGS', [os.path.join(lib, archives[0])])
    cfg.msg('Neural-ART runtime', rt)
    cfg.msg('Neural-ART network', model)


# ---------------------------------------------------------------------------
# H.264 encoder: VeriSilicon H1 library (BSD-3), fetched outside the repo

@conf
def configure_venc(cfg):
    if 'NP_VENC_ENABLED=1' not in cfg.env.DEFINES:
        return
    if cfg.env.HAL_LIB != 'NP_HAL_N6':
        cfg.fatal('--enable-venc needs an STM32N6 board')
    path = cfg.options.venc_path or os.path.join(cfg.srcnode.abspath(), 'modules', 'VideoEncoder')
    if not os.path.isfile(os.path.join(path, 'inc', 'h264encapi.h')):
        cfg.fatal('H.264 encoder library not found (%s).\n'
                  'Run: python Tools/scripts/get_venc.py, or give --venc-path=<folder>' % path)
    path = os.path.abspath(path)
    sources = []
    for sub in ('common', 'h264'):
        d = os.path.join(path, 'source', sub)
        sources += sorted(os.path.join(d, f) for f in os.listdir(d)
                          if f.endswith('.c'))
    cfg.env.VENC_SOURCES = sources
    cfg.env.append_value('INCLUDES', [os.path.join(path, 'inc'),
                                      os.path.join(path, 'source', 'common'),
                                      os.path.join(path, 'source', 'h264')])
    cfg.env.VENC_PREFIX = cfg.srcnode.find_node('libraries/NP_HAL_N6/venc_prefix.h').abspath()
    cfg.msg('H.264 encoder', path)


# ---------------------------------------------------------------------------
# H.264 software encoder for SITL: minih264 (CC0), fetched outside the repo

@conf
def configure_swh264(cfg):
    if 'NP_SWH264_ENABLED=1' not in cfg.env.DEFINES:
        return
    if cfg.env.HAL_LIB != 'NP_HAL_SITL':
        cfg.fatal('--enable-swh264 is for SITL; the board uses the VENC (--enable-venc)')
    path = cfg.options.minih264_path or os.path.join(cfg.srcnode.abspath(), 'modules', 'minih264')
    if not os.path.isfile(os.path.join(path, 'minih264e.h')):
        cfg.fatal('minih264 not found (%s).\n'
                  'Run: python Tools/scripts/get_minih264.py, or give --minih264-path=<folder>' % path)
    cfg.env.SWH264_SOURCES = [cfg.srcnode.find_node('libraries/NP_VideoEncoder/sw/minih264e.c').abspath()]
    cfg.env.append_value('INCLUDES', [os.path.abspath(path)])
    # the header's structures depend on these: same values in the library and in N6Pilot
    cfg.env.append_value('DEFINES', ['H264E_SVC_API=0', 'H264E_MAX_THREADS=0'])
    cfg.msg('H.264 software encoder', os.path.abspath(path))


# ---------------------------------------------------------------------------
# STM32N6 firmware: .elf -> .bin and size report
# ---------------------------------------------------------------------------
class n6_bin(Task.Task):
    color = 'CYAN'
    run_str = '${OBJCOPY} -O binary -R .norx ${SRC} ${TGT}'


class n6_norhex(Task.Task):
    """the NOR flash part of the image (.norx), if any, as Intel HEX"""
    color = 'CYAN'

    def run(self):
        out = self.outputs[0].abspath()
        r = self.exec_command(self.env.OBJCOPY + ['-O', 'ihex', '-j', '.norx',
                                                   self.inputs[0].abspath(), out])
        if r == 0 and os.path.getsize(out) <= 16:
            os.remove(out)          # nothing in NOR: no file
            open(out, 'w').close()
        return r


class n6_size(Task.Task):
    color = 'BLUE'
    always_run = True

    def run(self):
        out = self.generator.bld.cmd_and_log(self.env.SIZE + [self.inputs[0].abspath()], quiet=0)
        return 0 if out is not None else 1


@feature('n6_firmware')
@after_method('apply_link')
def n6_firmware(self):
    elf = self.link_task.outputs[0]
    self.create_task('n6_bin', elf, elf.change_ext('.bin'))
    self.create_task('n6_norhex', elf, elf.change_ext('_nor.hex'))
    self.create_task('n6_size', elf)


# ---------------------------------------------------------------------------
# Code generators, run at configure time (re-run configure after updating
# modules/mavlink or modules/DroneCAN)
# ---------------------------------------------------------------------------
def _run_python(cfg, args, pythonpath):
    env = dict(os.environ)
    env['PYTHONPATH'] = os.pathsep.join(pythonpath + [env.get('PYTHONPATH', '')])
    cmd = [sys.executable] + args
    cfg.to_log(' '.join(cmd))
    p = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    cfg.to_log(p.stdout)
    if p.returncode != 0:
        cfg.fatal('generator failed:\n' + ' '.join(cmd) + '\n' + p.stdout[-2000:])


@conf
def generate_mavlink(cfg):
    """MAVLink v2 C headers (common dialect) from modules/mavlink, via pymavlink's mavgen."""
    top = cfg.srcnode.abspath()
    xml = os.path.join(top, 'modules', 'mavlink', 'message_definitions', 'v1.0', 'common.xml')
    out = cfg.bldnode.make_node('generated/' + cfg.env.BOARD + '/GCS_MAVLink/include/mavlink/v2.0').abspath()
    _run_python(cfg, [os.path.join(top, 'modules', 'pymavlink', 'tools', 'mavgen.py'),
                      '--lang=C', '--wire-protocol=2.0', '--no-validate', '--output=' + out, xml],
                [os.path.join(top, 'modules')])
    cfg.msg('MAVLink headers', 'generated (common dialect)')


@conf
def generate_dronecan(cfg, messages):
    """DroneCAN C serializers for the listed messages, via dronecan_dsdlc."""
    try:
        import em  # noqa: F401  (empy 3.3.4, needed by dronecan_dsdlc)
    except ImportError:
        cfg.fatal('dronecan_dsdlc needs empy 3.3.4: %s -m pip install empy==3.3.4' % sys.executable)
    top = cfg.srcnode.abspath()
    dsdl = os.path.join(top, 'modules', 'DroneCAN', 'DSDL')
    out = cfg.bldnode.make_node('generated/' + cfg.env.BOARD + '/dsdlc_generated')
    _run_python(cfg, [os.path.join(top, 'modules', 'DroneCAN', 'dronecan_dsdlc', 'dronecan_dsdlc.py'),
                      '-O', out.abspath()] + [os.path.join(dsdl, d) for d in ('uavcan', 'dronecan')],
                [os.path.join(top, 'modules', 'DroneCAN', 'pydronecan')])
    sources = []
    for m in messages:
        n = out.find_node('src/%s.c' % m)
        if n is None:
            cfg.fatal('DroneCAN message not generated: ' + m)
        sources.append(n.abspath())
    canard = cfg.srcnode.find_node('modules/DroneCAN/libcanard/canard.c')
    cfg.env.DRONECAN_SOURCES = [canard.abspath()] + sources
    cfg.env.append_value('INCLUDES', [out.make_node('include').abspath(),
                                      cfg.srcnode.find_dir('modules/DroneCAN/libcanard').abspath()])
    cfg.msg('DroneCAN code', 'generated (%d messages)' % len(messages))
