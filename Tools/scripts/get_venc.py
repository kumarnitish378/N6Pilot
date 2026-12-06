#!/usr/bin/env python3
"""Fetch the VeriSilicon H1 (VC8000NanoE) H.264 encoder library for the STM32N6 VENC.

The library comes from STM32CubeN6 (Middlewares/Third_Party/VideoEncoder),
dual-licensed GPL-2.0 / BSD-3-Clause by VeriSilicon; N6Pilot uses it under
BSD-3-Clause. It is not stored in this repository. Only the encoder library
is fetched; N6Pilot has its own hardware layer (NP_HAL_N6/venc_ewl.cpp).

  python Tools/scripts/get_venc.py                 # -> modules/VideoEncoder
  python Tools/scripts/get_venc.py --dest <folder>
  ./waf configure --board N6570-DK --enable-venc [--venc-path=<folder>]
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile

REPO = 'https://github.com/STMicroelectronics/STM32CubeN6.git'
SUBDIR = 'Middlewares/Third_Party/VideoEncoder'


def git(*args, cwd=None):
    subprocess.run(['git', *args], cwd=cwd, check=True)


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--dest', default=os.path.join(root, 'modules', 'VideoEncoder'))
    ap.add_argument('--ref', default='HEAD', help='STM32CubeN6 branch, tag or commit')
    args = ap.parse_args()

    if os.path.isfile(os.path.join(args.dest, 'inc', 'h264encapi.h')):
        print(f'have {args.dest}')
        return
    with tempfile.TemporaryDirectory() as tmp:
        git('init', '-q', cwd=tmp)
        git('remote', 'add', 'origin', REPO, cwd=tmp)
        git('config', 'core.sparseCheckout', 'true', cwd=tmp)
        with open(os.path.join(tmp, '.git', 'info', 'sparse-checkout'), 'w') as f:
            f.write(f'{SUBDIR}/inc/\n{SUBDIR}/source/\n{SUBDIR}/LICENSE.md\n{SUBDIR}/st_readme.txt\n')
        print(f'fetching {SUBDIR} from {REPO}')
        git('fetch', '-q', '--depth', '1', '--filter=blob:none', 'origin', args.ref, cwd=tmp)
        git('checkout', '-q', 'FETCH_HEAD', cwd=tmp)
        src = os.path.join(tmp, *SUBDIR.split('/'))
        if not os.path.isfile(os.path.join(src, 'inc', 'h264encapi.h')):
            sys.exit('the encoder library was not in the checkout')
        os.makedirs(os.path.dirname(args.dest), exist_ok=True)
        shutil.copytree(src, args.dest)
    print(f'done: {args.dest}')


if __name__ == '__main__':
    main()
