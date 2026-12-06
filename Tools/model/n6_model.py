#!/usr/bin/env python3
"""N6Pilot model workflow: train -> test on the host -> convert for the NPU -> deploy.

  python Tools/model/n6_model.py fetch                      # ST Model Zoo person detector + test images
  python Tools/model/n6_model.py test  test_images          # run the .tflite in Python, save annotated images
  python Tools/model/n6_model.py sitl                       # print the commands for a full SITL run
  python Tools/model/n6_model.py train --services ../stm32ai-modelzoo-services --config Tools/model/configs/person_yolox_finetune.yaml
  python Tools/model/n6_model.py convert models/my_model.tflite     # ST Edge AI Core -> Neural-ART C code

Steps and the tools they need:
  train    ST Model Zoo services (github.com/STMicroelectronics/stm32ai-modelzoo-services,
           cloned next to N6Pilot, with its own Python requirements / TensorFlow)
  test     numpy + opencv + ai-edge-litert (Tools/vision/requirements.txt)
  convert  ST Edge AI Core `stedgeai` CLI on PATH (free download from st.com)
  deploy   ./waf configure --board N6570-DK --enable-npu-neuralart --npu-model=build/models/<name>
           ./waf persondetect --upload; weights once: uploader_n6.py --flash-weights

A model whose output layout is new also needs a decoder in libraries/NP_ObjectDetect
and an entry in NP_ObjectDetect_Models.cpp.
"""
import argparse
import os
import shutil
import subprocess
import sys

TOP = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))


def run(cmd, cwd=None):
    print('>', ' '.join(cmd))
    r = subprocess.run(cmd, cwd=cwd)
    if r.returncode != 0:
        sys.exit(r.returncode)


def cmd_fetch(args):
    run([sys.executable, os.path.join(TOP, 'Tools', 'scripts', 'get_assets.py')])


def cmd_test(args):
    cmd = [sys.executable, os.path.join(TOP, 'Tools', 'vision', 'check_model.py')] + args.inputs
    if args.model:
        cmd += ['--model', args.model]
    run(cmd + ['--conf', str(args.conf), '--out', args.out])


def cmd_sitl(args):
    exe = 'build/sitl/bin/persondetect' + ('.exe' if os.name == 'nt' else '')
    print(f"""Run each in its own terminal, from {TOP}:
  python Tools/vision/nn_server.py {('--model ' + args.model) if args.model else ''}
  python Tools/vision/display_viewer.py
  {exe} --camera=udp --npu=sitl --display=udp
  python Tools/vision/udp_sender.py --source test_images --size 256x256 --fps 5
The app decodes the model output with the same C++ code that runs on the board.""")


def cmd_train(args):
    svc = os.path.abspath(args.services)
    main = os.path.join(svc, 'object_detection', 'stm32ai_main.py')
    if not os.path.isfile(main):
        sys.exit(f'ST Model Zoo services not found at {svc}\n'
                 'git clone https://github.com/STMicroelectronics/stm32ai-modelzoo-services')
    cfg = os.path.abspath(args.config)
    run([sys.executable, main, '--config-path', os.path.dirname(cfg),
         '--config-name', os.path.basename(cfg)], cwd=os.path.dirname(main))
    print('trained models are under', os.path.join(svc, 'object_detection', 'experiments_outputs'))


MPOOL_DIR = os.path.join(TOP, 'Tools', 'model', 'mpools')
WEIGHTS_ADDRESS = 0x70380000        # NOR flash, memory-mapped (see n6pilot_n6570dk.mpool)


def write_ihex(data, base, path):
    """Intel HEX with extended linear address records."""
    def rec(addr16, rtype, payload):
        b = bytes([len(payload), addr16 >> 8, addr16 & 0xFF, rtype]) + payload
        return ':' + b.hex().upper() + '%02X' % ((-sum(b)) & 0xFF) + '\n'
    out = []
    upper = None
    for off in range(0, len(data), 16):
        addr = base + off
        if addr >> 16 != upper:
            upper = addr >> 16
            out.append(rec(0, 4, bytes([upper >> 8, upper & 0xFF])))
        out.append(rec(addr & 0xFFFF, 0, data[off:off + 16]))
    out.append(rec(0, 1, b''))
    with open(path, 'w') as f:
        f.writelines(out)


def cmd_convert(args):
    stedgeai = shutil.which('stedgeai')
    if stedgeai is None:
        sys.exit('stedgeai not found: install ST Edge AI Core and add it to PATH')
    model = os.path.abspath(args.model)
    name = os.path.splitext(os.path.basename(model))[0]
    out = os.path.join(TOP, 'build', 'models', name)
    ws = os.path.join(out, 'ws')
    os.makedirs(out, exist_ok=True)
    # memory map: Tools/model/mpools (NPU RAM, upper half of the PSRAM, weights in NOR flash)
    run([stedgeai, 'generate', '--model', model, '--target', 'stm32n6',
         '--st-neural-art', 'n6pilot@' + os.path.join(MPOOL_DIR, 'neuralart_n6570dk.json'),
         '--input-data-type', 'uint8', '--output-data-type', 'int8',
         '--output', out, '--workspace', ws], cwd=MPOOL_DIR)

    for f in ('network.c', 'network_ecblobs.h'):
        if not os.path.isfile(os.path.join(out, f)):
            sys.exit(f'stedgeai did not write {f} to {out}')
    raw = os.path.join(out, 'network_atonbuf.xSPI2.raw')
    if os.path.isfile(raw):
        with open(raw, 'rb') as f:
            data = f.read()
        hexfile = os.path.join(out, 'network_weights.hex')
        write_ihex(data, WEIGHTS_ADDRESS, hexfile)
        print(f'weights: {len(data)} bytes at 0x{WEIGHTS_ADDRESS:08X} -> {hexfile}')
    else:
        hexfile = None
        print('no weights file for the external flash (all weights are in the C code)')

    rel = os.path.relpath(out, TOP)
    print(f"""
network C code in {rel}
next:
  ./waf configure --board N6570-DK --enable-npu-neuralart --npu-model={rel}
  ./waf persondetect""")
    if hexfile:
        print(f'  python Tools/scripts/uploader_n6.py --flash-weights {os.path.relpath(hexfile, TOP)}'
              ' --flash-weights build/N6570-DK/bin/persondetect_nor.hex   # over ST-LINK')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('fetch', help='download the ST Model Zoo person detector and test images')
    p = sub.add_parser('test', help='run a model on images in Python (reference decode)')
    p.add_argument('inputs', nargs='+')
    p.add_argument('--model', default=None)
    p.add_argument('--conf', type=float, default=0.5)
    p.add_argument('--out', default=os.path.join(TOP, 'out', 'check'))
    p = sub.add_parser('sitl', help='how to run a model end to end in SITL')
    p.add_argument('--model', default=None)
    p = sub.add_parser('train', help='train / fine-tune with ST Model Zoo services')
    p.add_argument('--services', required=True, help='path to stm32ai-modelzoo-services')
    p.add_argument('--config', required=True, help='Hydra YAML, e.g. Tools/model/configs/*.yaml')
    p = sub.add_parser('convert', help='compile a .tflite/.onnx for the Neural-ART NPU')
    p.add_argument('model')
    args = ap.parse_args()
    globals()['cmd_' + args.cmd](args)


if __name__ == '__main__':
    main()
