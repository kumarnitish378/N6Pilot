#!/usr/bin/env python3
"""Build and run the STM32N6 H.264 driver host test (see main.cpp).

Compiles libraries/NP_HAL_N6/venc.cpp and the VeriSilicon encoder library
with the host compilers (gcc / g++, MinGW on Windows) against a model of the
VENC registers, then runs it. The library is the one fetched by
Tools/scripts/get_venc.py.

  python Tools/tests/venc_host/run.py [--venc-path modules/VideoEncoder]
"""
import argparse
import glob
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))


def run(cmd):
    r = subprocess.run(cmd)
    if r.returncode != 0:
        sys.exit(f'failed: {" ".join(cmd[:3])} ...')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--venc-path', default=os.path.join(ROOT, 'modules', 'VideoEncoder'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'build', 'venc_host'))
    args = ap.parse_args()
    venc = os.path.abspath(args.venc_path)
    if not os.path.isfile(os.path.join(venc, 'inc', 'h264encapi.h')):
        sys.exit(f'encoder library not found in {venc}: run python Tools/scripts/get_venc.py')

    # the driver and the stand-in headers side by side: venc.cpp's own
    # "NP_HAL_N6.h" / "n6_regs.h" includes must find the stand-ins
    src = os.path.join(args.out, 'src')
    obj = os.path.join(args.out, 'obj')
    shutil.rmtree(src, ignore_errors=True)
    os.makedirs(src)
    os.makedirs(obj, exist_ok=True)
    hal = os.path.join(ROOT, 'libraries', 'NP_HAL_N6')
    for f in ('venc.cpp', 'venc.h', 'venc_prefix.h'):
        shutil.copy(os.path.join(hal, f), src)
    for f in ('NP_HAL_N6.h', 'n6_regs.h'):
        shutil.copy(os.path.join(HERE, 'shim', f), src)
    shutil.copy(os.path.join(HERE, 'main.cpp'), src)

    inc = ['-I' + os.path.join(venc, d) for d in ('inc', 'source/common', 'source/h264')]
    objs = []
    for c in sorted(glob.glob(os.path.join(venc, 'source', 'common', '*.c')) +
                    glob.glob(os.path.join(venc, 'source', 'h264', '*.c'))):
        o = os.path.join(obj, os.path.basename(c) + '.o')
        if not os.path.exists(o) or os.path.getmtime(o) < os.path.getmtime(c):
            run(['gcc', '-c', '-O1', '-w', '-std=gnu11', '-include', os.path.join(src, 'venc_prefix.h')] + inc +
                [c, '-o', o])
        objs.append(o)

    exe = os.path.join(args.out, 'venc_host' + ('.exe' if os.name == 'nt' else ''))
    # the hardware gets 32-bit bus addresses: keep the test's buffers below 4 GB
    if os.name == 'nt':
        low = ['-Wl,--image-base=0x10000000', '-Wl,--disable-dynamicbase', '-Wl,--disable-high-entropy-va']
    else:
        low = ['-no-pie']
    run(['g++', '-std=gnu++17', '-O1', '-g', '-Wall', '-Wno-unused-function',
         '-I' + os.path.join(HERE, 'shim'), '-I' + os.path.join(ROOT, 'libraries'), '-I' + src] + inc +
        [os.path.join(src, 'main.cpp')] + objs + ['-o', exe] + low)
    sys.exit(subprocess.run([exe]).returncode)


if __name__ == '__main__':
    main()
