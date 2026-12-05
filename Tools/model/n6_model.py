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
  deploy   ./waf configure --board N6570-DK --enable-npu-neuralart && ./waf persondetect --upload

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


def cmd_convert(args):
    stedgeai = shutil.which('stedgeai')
    if stedgeai is None:
        sys.exit('stedgeai not found: install ST Edge AI Core and add it to PATH')
    name = os.path.splitext(os.path.basename(args.model))[0]
    out = os.path.join(TOP, 'build', 'models', name)
    os.makedirs(out, exist_ok=True)
    run([stedgeai, 'generate', '--model', args.model, '--target', 'stm32n6', '--st-neural-art',
         '--output', out, '--workspace', os.path.join(out, 'ws')])
    print(f'network C code + weights in {out}\n'
          'NOTE: the NP_NPU_NeuralART backend that links this is not implemented yet (needs the board).')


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
