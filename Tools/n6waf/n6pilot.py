# encoding: utf-8
"""
waf helpers for N6Pilot applications (modelled on ArduPilot's ardupilotwaf.py).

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
    bld.stlib(source=sources, target=name, **kw)


@conf
def np_program(bld, program_name, use, program_groups=('bin',), **kw):
    features = ['cxx', 'cxxprogram']
    if bld.env.HAL_LIB == 'NP_HAL_N6':
        features.append('n6_firmware')
    bld(features=features,
        source=bld.path.ant_glob('*.cpp'),
        target='#bin/' + program_name,     # '#': relative to build/<board>
        name=program_name,
        use=use,
        **kw)
    for g in program_groups:
        PROGRAM_GROUPS.setdefault(g, []).append(program_name)


# ---------------------------------------------------------------------------
# STM32N6 firmware: .elf -> .bin and size report
# ---------------------------------------------------------------------------
class n6_bin(Task.Task):
    color = 'CYAN'
    run_str = '${OBJCOPY} -O binary ${SRC} ${TGT}'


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
    """MAVLink v2 C headers from modules/mavlink (ArduPilot dialect), via pymavlink's mavgen."""
    top = cfg.srcnode.abspath()
    xml = os.path.join(top, 'modules', 'mavlink', 'message_definitions', 'v1.0', 'ardupilotmega.xml')
    out = cfg.bldnode.make_node('generated/' + cfg.env.BOARD + '/GCS_MAVLink/include/mavlink/v2.0').abspath()
    _run_python(cfg, [os.path.join(top, 'modules', 'pymavlink', 'tools', 'mavgen.py'),
                      '--lang=C', '--wire-protocol=2.0', '--no-validate', '--output=' + out, xml],
                [os.path.join(top, 'modules')])
    cfg.msg('MAVLink headers', 'generated (ardupilotmega dialect)')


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
                      '-O', out.abspath()] + [os.path.join(dsdl, d) for d in ('uavcan', 'dronecan', 'ardupilot')],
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
