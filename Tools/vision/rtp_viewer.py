#!/usr/bin/env python3
"""Receive the VideoStream RTP/JPEG stream (RFC 2435) and show or save it.

  python Tools/vision/rtp_viewer.py --port 5600
  python Tools/vision/rtp_viewer.py --port 5600 --save out/rtp --count 20 --no-window

ffplay / VLC can play the stream too, from the SDP the firmware prints:
  ffplay -protocol_whitelist file,udp,rtp stream.sdp
"""
import argparse
import os
import socket
import struct
import sys
import time

import numpy as np

try:
    import cv2
except ImportError:
    sys.exit('needs opencv: pip install -r Tools/vision/requirements.txt')

# ITU-T T.81 Annex K.3 Huffman tables: (class/id, bits, values)
DC_VALS = bytes(range(12))
AC_LUMA_VALS = bytes.fromhex(
    '01020300041105122131410613516107227114328191a1082342b1c11552d1f0'
    '2433627282090a161718191a25262728292a3435363738393a43444546474849'
    '4a535455565758595a636465666768696a737475767778797a83848586878889'
    '8a92939495969798999aa2a3a4a5a6a7a8a9aab2b3b4b5b6b7b8b9bac2c3c4c5'
    'c6c7c8c9cad2d3d4d5d6d7d8d9dae1e2e3e4e5e6e7e8e9eaf1f2f3f4f5f6f7f8'
    'f9fa')
AC_CHROMA_VALS = bytes.fromhex(
    '000102031104052131061241510761711322328108144291a1b1c109233352f0'
    '156272d10a162434e125f11718191a262728292a35363738393a434445464748'
    '494a535455565758595a636465666768696a737475767778797a828384858687'
    '88898a92939495969798999aa2a3a4a5a6a7a8a9aab2b3b4b5b6b7b8b9bac2c3'
    'c4c5c6c7c8c9cad2d3d4d5d6d7d8d9dae2e3e4e5e6e7e8e9eaf2f3f4f5f6f7f8'
    'f9fa')
HUFF = [
    (0x00, bytes([0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0]), DC_VALS),
    (0x10, bytes([0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d]), AC_LUMA_VALS),
    (0x01, bytes([0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0]), DC_VALS),
    (0x11, bytes([0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77]), AC_CHROMA_VALS),
]
assert len(AC_LUMA_VALS) == 162 and len(AC_CHROMA_VALS) == 162


def jfif(width, height, jtype, qtables, scan):
    """Headers for an RFC 2435 frame (types 0/1, tables given in zigzag order)."""
    seg = []
    seg.append(b'\xff\xd8')
    dqt = b''
    for i, t in enumerate(qtables):
        dqt += bytes([i]) + t
    seg.append(b'\xff\xdb' + struct.pack('>H', 2 + len(dqt)) + dqt)
    ysamp = 0x22 if jtype == 1 else 0x21
    sof = struct.pack('>BHHB', 8, height, width, 3) + bytes([1, ysamp, 0, 2, 0x11, 1, 3, 0x11, 1])
    seg.append(b'\xff\xc0' + struct.pack('>H', 2 + len(sof)) + sof)
    dht = b''.join(bytes([c]) + bits + vals for c, bits, vals in HUFF)
    seg.append(b'\xff\xc4' + struct.pack('>H', 2 + len(dht)) + dht)
    sos = bytes([3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0])
    seg.append(b'\xff\xda' + struct.pack('>H', 2 + len(sos)) + sos)
    return b''.join(seg) + scan + b'\xff\xd9'


class Depacketizer:
    def __init__(self):
        self.ts = None
        self.parts = {}
        self.q = None
        self.info = None
        self.lost = 0

    def push(self, pkt):
        """Returns a complete JPEG file when the marker packet arrives."""
        if len(pkt) < 20 or pkt[0] >> 6 != 2:
            return None
        marker = pkt[1] & 0x80
        ts = struct.unpack('>I', pkt[4:8])[0]
        p = pkt[12:]
        off = (p[1] << 16) | (p[2] << 8) | p[3]
        jtype, q, w8, h8 = p[4], p[5], p[6], p[7]
        data = p[8:]
        if ts != self.ts:
            self.ts, self.parts, self.q = ts, {}, None
        if off == 0 and q >= 128:
            length = struct.unpack('>H', data[2:4])[0]
            tables = data[4:4 + length]
            self.q = [tables[i:i + 64] for i in range(0, length, 64)]
            data = data[4 + length:]
        self.info = (w8 * 8, h8 * 8, jtype)
        self.parts[off] = data
        if not marker:
            return None
        scan, pos = b'', 0
        for o in sorted(self.parts):
            if o != pos:
                self.lost += 1
                return None
            scan += self.parts[o]
            pos += len(self.parts[o])
        if self.q is None:
            self.lost += 1
            return None
        w, h, jtype = self.info
        return jfif(w, h, jtype, self.q, scan)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--port', type=int, default=5600)
    ap.add_argument('--save', default=None, help='write frames as .jpg into this folder')
    ap.add_argument('--count', type=int, default=0, help='stop after N frames')
    ap.add_argument('--no-window', action='store_true')
    ap.add_argument('--timeout', type=float, default=10.0, help='give up after this long without packets')
    args = ap.parse_args()

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4 << 20)
    sock.bind(('0.0.0.0', args.port))
    sock.settimeout(args.timeout)
    if args.save:
        os.makedirs(args.save, exist_ok=True)
    dep = Depacketizer()
    frames, t0 = 0, time.time()
    print(f'listening on udp {args.port}')
    while True:
        try:
            pkt, _ = sock.recvfrom(65536)
        except socket.timeout:
            print('no packets')
            break
        jpg = dep.push(pkt)
        if jpg is None:
            continue
        img = cv2.imdecode(np.frombuffer(jpg, np.uint8), cv2.IMREAD_COLOR)
        if img is None:
            print('frame does not decode')
            dep.lost += 1
            continue
        frames += 1
        if args.save:
            with open(os.path.join(args.save, f'frame_{frames:05d}.jpg'), 'wb') as f:
                f.write(jpg)
        if frames % 25 == 0 or frames == 1:
            print(f'frame {frames}: {img.shape[1]}x{img.shape[0]}, {len(jpg)} bytes, '
                  f'{frames / max(time.time() - t0, 1e-3):.1f} fps, lost {dep.lost}')
        if not args.no_window:
            cv2.imshow('N6Pilot RTP', img)
            if cv2.waitKey(1) == 27:
                break
        if args.count and frames >= args.count:
            break
    print(f'{frames} frames, {dep.lost} lost')
    sys.exit(0 if frames > 0 else 1)


if __name__ == '__main__':
    main()
