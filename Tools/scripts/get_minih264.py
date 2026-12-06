#!/usr/bin/env python3
"""Fetch minih264, the software H.264 encoder used by SITL.

minih264 (https://github.com/lieff/minih264) is one C header, dedicated to the
public domain (CC0 1.0). It is not stored in this repository: this script
downloads a fixed commit and checks its hash.

  python Tools/scripts/get_minih264.py                 # -> modules/minih264
  python Tools/scripts/get_minih264.py --dest <folder>
  ./waf configure --board sitl --enable-swh264 [--minih264-path=<folder>]
"""
import argparse
import hashlib
import os
import sys
import urllib.request

COMMIT = 'fb3fa2faf21d588b39ab68999a919940abe301a5'
URL = 'https://raw.githubusercontent.com/lieff/minih264/%s/%s'
FILES = {
    'minih264e.h': '292bc580b3a8cd02d7e4cf7b738736276662a4a3acb9821c1ab2d493d0a2a199',
    'LICENSE': '6a1ee543e5282cd9061881edf462e6fdab181f328da71fc2c9a6950a80e94d01',
}


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--dest', default=os.path.join(root, 'modules', 'minih264'))
    args = ap.parse_args()

    if os.path.isfile(os.path.join(args.dest, 'minih264e.h')):
        print(f'have {args.dest}')
        return
    os.makedirs(args.dest, exist_ok=True)
    for name, sha in FILES.items():
        url = URL % (COMMIT, name)
        print(f'fetching {url}')
        with urllib.request.urlopen(url, timeout=60) as r:
            data = r.read()
        got = hashlib.sha256(data).hexdigest()
        if got != sha:
            sys.exit(f'{name}: sha256 {got}, expected {sha}')
        with open(os.path.join(args.dest, name), 'wb') as f:
            f.write(data)
    print(f'done: {args.dest}')


if __name__ == '__main__':
    main()
