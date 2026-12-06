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

NPU weights go to the external NOR flash, through the ST-LINK (SWD) and the
flash loader that comes with STM32CubeProgrammer. Board in development mode:

  python Tools/scripts/uploader_n6.py --flash-weights build/models/<name>/network_weights.hex       --flash-weights build/N6570-DK/bin/persondetect_nor.hex

A Neural-ART build also writes <app>_nor.hex (the network's epoch-controller
command blobs, too big for the RAM image); program it the same way after each
rebuild of the model.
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
    ap.add_argument('firmware', nargs='?', help='raw .bin from the build')
    ap.add_argument('--flash-weights', action='append', default=[], metavar='HEX',
                    help='program a .hex into the NOR flash over ST-LINK: NPU weights (n6_model.py convert) '
                         'or <app>_nor.hex from the build; may be repeated')
    ap.add_argument('--loader', default=None,
                    help='external flash loader (.stldr); default: MX66UW1G45G_STM32N6570-DK.stldr '
                         'from STM32CubeProgrammer')
    ap.add_argument('--port', default=None, help='serial port, e.g. COM5 or /dev/ttyACM0')
    ap.add_argument('--baud', type=int, default=115200)
    ap.add_argument('--address', default='0x34180400', help='load address (code start, after the 1 KB header)')
    ap.add_argument('--programmer', default=None, help='path to STM32_Programmer_CLI')
    ap.add_argument('--signer', default=None, help='path to STM32_SigningTool_CLI')
    ap.add_argument('--no-sign', action='store_true', help='firmware is already signed')
    args = ap.parse_args()

    if args.flash_weights:
        prog = find_tool('STM32_Programmer_CLI', args.programmer)
        loader = args.loader or os.path.join(os.path.dirname(prog), 'ExternalLoader',
                                             'MX66UW1G45G_STM32N6570-DK.stldr')
        if not os.path.isfile(loader):
            sys.exit(f'flash loader not found: {loader} (give --loader)')
        for hexfile in args.flash_weights:
            if os.path.getsize(hexfile) == 0:
                print(f'{hexfile}: empty, skipped')
                continue
            run([prog, '-c', 'port=SWD', 'mode=HOTPLUG', '-el', loader, '-hardRst', '-w', hexfile])
        print('NOR flash programmed')
        if not args.firmware:
            return

    if not args.firmware:
        sys.exit('give the firmware .bin (or --flash-weights)')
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
