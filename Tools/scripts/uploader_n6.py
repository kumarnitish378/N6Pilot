#!/usr/bin/env python3
"""Load N6Pilot firmware into an STM32N6 through the ROM bootloader over UART.

UNVERIFIED: written before the board was available; check against the
STM32N6570-DK user manual on first use.

Uses STM32CubeProgrammer's command-line tool (STM32_Programmer_CLI), which must
be on PATH (or pass --programmer). No IDE is needed.

Board setup for serial boot (STM32N6570-DK): set BOOT1 = 1 (BOOT0 don't care),
connect the ST-LINK virtual COM port (or USART1 on the header), reset.

The STM32N6 boot ROM only starts images that carry an ST header, so the binary
is first signed with STM32_SigningTool_CLI (part of STM32CubeProgrammer) in
"no authentication" mode, then written to RAM at --address and started.

  python Tools/scripts/uploader_n6.py --port COM5 build/N6570-DK/bin/persondetect.bin
  ./waf persondetect --upload --upload-port /dev/ttyACM0
"""
import argparse
import os
import shutil
import subprocess
import sys


def find_tool(name, override):
    if override:
        return override
    exe = shutil.which(name) or shutil.which(name + '.exe')
    if exe is None:
        sys.exit(f"{name} not found: install STM32CubeProgrammer and add its bin folder to PATH")
    return exe


def run(cmd):
    print('>', ' '.join(cmd))
    r = subprocess.run(cmd)
    if r.returncode != 0:
        sys.exit(f"failed ({r.returncode}): {cmd[0]}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('firmware', help='raw .bin from the build')
    ap.add_argument('--port', default=None, help='serial port, e.g. COM5 or /dev/ttyACM0')
    ap.add_argument('--baud', type=int, default=115200)
    ap.add_argument('--address', default='0x34180400', help='load address (code start, after the 1 KB header)')
    ap.add_argument('--programmer', default=None, help='path to STM32_Programmer_CLI')
    ap.add_argument('--signer', default=None, help='path to STM32_SigningTool_CLI')
    ap.add_argument('--no-sign', action='store_true', help='firmware is already signed')
    args = ap.parse_args()

    if not args.port:
        sys.exit('--port is required (e.g. --upload-port COM5)')
    fw = args.firmware
    if not os.path.isfile(fw):
        sys.exit(f'not found: {fw}')

    load = int(args.address, 0)
    if not args.no_sign:
        signer = find_tool('STM32_SigningTool_CLI', args.signer)
        signed = os.path.splitext(fw)[0] + '-trusted.bin'
        # header is placed 0x400 before the code; the ROM jumps to the entry in the image
        run([signer, '-bin', fw, '-nk', '-of', '0x80000000', '-t', 'fsbl', '-hv', '2.3',
             '-o', signed, '-dump', signed, '--silent'])
        fw, load = signed, load - 0x400

    prog = find_tool('STM32_Programmer_CLI', args.programmer)
    run([prog, '-c', f'port={args.port}', f'br={args.baud}',
         '-w', fw, hex(load), '-v', '-g', hex(int(args.address, 0))])
    print('done')


if __name__ == '__main__':
    main()
