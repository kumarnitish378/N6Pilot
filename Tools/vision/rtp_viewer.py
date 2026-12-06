#!/usr/bin/env python3
"""Receive the VideoStream RTP stream and show or save it.

The payload type picks the decoder:
  26  JPEG  (RFC 2435), decoded with OpenCV
  96  H.264 (RFC 6184: single NAL units, STAP-A, FU-A), decoded with PyAV
      (pip install av) when it is installed. Without it, --save-h264 writes
      the stream and it is decoded with OpenCV when the viewer stops.

  python Tools/vision/rtp_viewer.py --port 5600
  python Tools/vision/rtp_viewer.py --port 5600 --save out/rtp --count 20 --no-window
  python Tools/vision/rtp_viewer.py --port 5600 --save-h264 out/stream.h264 --count 100 --no-window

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

try:
    import av       # optional: live H.264 decoding
except ImportError:
    av = None

PT_JPEG, PT_H264 = 26, 96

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


def rtp_header(pkt):
    """(payload type, marker, sequence, timestamp, payload) or None."""
    if len(pkt) < 12 or pkt[0] >> 6 != 2:
        return None
    cc = pkt[0] & 0x0F
    off = 12 + 4 * cc
    if pkt[0] & 0x10:                       # header extension
        if len(pkt) < off + 4:
            return None
        off += 4 + 4 * struct.unpack('>H', pkt[off + 2:off + 4])[0]
    end = len(pkt)
    if pkt[0] & 0x20:                       # padding
        end -= pkt[-1]
    if off > end:
        return None
    seq, ts = struct.unpack('>HI', pkt[2:8])
    return pkt[1] & 0x7F, bool(pkt[1] & 0x80), seq, ts, pkt[off:end]


class H264Depacketizer:
    """RFC 6184 -> Annex B access units (one per marker bit)."""
    START = b'\x00\x00\x00\x01'

    def __init__(self):
        self.seq = None
        self.au = bytearray()
        self.fu = None              # FU-A being reassembled
        self.broken = False         # a packet of this access unit is missing
        self.lost = 0               # packets
        self.bad_units = 0          # access units dropped
        self.nal_types = {}

    def _nal(self, nal):
        t = nal[0] & 0x1F
        self.nal_types[t] = self.nal_types.get(t, 0) + 1
        self.au += self.START + nal

    def push(self, marker, seq, payload):
        """Returns (access unit, has IDR) when the marker packet arrives."""
        if self.seq is not None and seq != (self.seq + 1) & 0xFFFF:
            self.lost += (seq - self.seq - 1) & 0xFFFF
            self.broken = True
            self.fu = None
        self.seq = seq
        if not payload:
            return None
        t = payload[0] & 0x1F
        if 1 <= t <= 23:
            self._nal(payload)
        elif t == 24:                           # STAP-A
            i = 1
            while i + 2 <= len(payload):
                n = struct.unpack('>H', payload[i:i + 2])[0]
                self._nal(payload[i + 2:i + 2 + n])
                i += 2 + n
        elif t == 28 and len(payload) > 2:      # FU-A
            hdr = payload[1]
            if hdr & 0x80:
                self.fu = bytearray([(payload[0] & 0xE0) | (hdr & 0x1F)])
            if self.fu is None:
                self.broken = True
            else:
                self.fu += payload[2:]
                if hdr & 0x40:
                    self._nal(bytes(self.fu))
                    self.fu = None
        else:
            self.broken = True
        if not marker:
            return None
        au, broken = bytes(self.au), self.broken or self.fu is not None
        self.au, self.fu, self.broken = bytearray(), None, False
        if broken or not au:
            self.bad_units += 1
            return None
        idr = any((au[i + 4] & 0x1F) == 5 for i in range(len(au) - 4)
                  if au[i:i + 4] == self.START)
        return au, idr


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


def decode_file(path):
    """Decode an Annex B file with OpenCV (FFmpeg): number of frames and the last one."""
    cap = cv2.VideoCapture(path, cv2.CAP_FFMPEG)
    n, last = 0, None
    while cap.isOpened():
        ok, img = cap.read()
        if not ok:
            break
        n, last = n + 1, img
    cap.release()
    return n, last


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--port', type=int, default=5600)
    ap.add_argument('--save', default=None, help='write frames into this folder (.jpg)')
    ap.add_argument('--save-h264', default=None, help='H.264: write the stream (Annex B) to this file')
    ap.add_argument('--count', type=int, default=0, help='stop after N frames')
    ap.add_argument('--no-window', action='store_true')
    ap.add_argument('--timeout', type=float, default=10.0, help='give up after this long without packets')
    args = ap.parse_args()

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 8 << 20)
    sock.bind(('0.0.0.0', args.port))
    sock.settimeout(args.timeout)
    if args.save:
        os.makedirs(args.save, exist_ok=True)
    if args.save_h264 and os.path.dirname(args.save_h264):
        os.makedirs(os.path.dirname(args.save_h264), exist_ok=True)
    jdep, hdep = Depacketizer(), H264Depacketizer()
    h264_out = None
    codec = None
    keyframes, waiting_idr, decode_errors = 0, True, 0
    frames, units, t0 = 0, 0, time.time()
    print(f'listening on udp {args.port}' + ('' if av else ' (no PyAV: H.264 is checked when the viewer stops)'))
    while True:
        try:
            pkt, _ = sock.recvfrom(65536)
        except socket.timeout:
            print('no packets')
            break
        hdr = rtp_header(pkt)
        if hdr is None:
            continue
        pt, marker, seq, ts, payload = hdr
        imgs, size = [], 0
        if pt == PT_JPEG:
            jpg = jdep.push(pkt)
            if jpg is None:
                continue
            img = cv2.imdecode(np.frombuffer(jpg, np.uint8), cv2.IMREAD_COLOR)
            if img is None:
                print('frame does not decode')
                jdep.lost += 1
                continue
            imgs, size = [img], len(jpg)
        elif pt == PT_H264:
            r = hdep.push(marker, seq, payload)
            if r is None:
                continue
            au, idr = r
            keyframes += idr
            if waiting_idr and not idr:
                continue                        # a decoder starts at an IDR frame
            waiting_idr = False
            units, size = units + 1, len(au)
            if args.save_h264:
                if h264_out is None:
                    h264_out = open(args.save_h264, 'wb')
                h264_out.write(au)
            if av is not None:
                if codec is None:
                    codec = av.CodecContext.create('h264', 'r')
                try:
                    imgs = [f.to_ndarray(format='bgr24') for f in codec.decode(av.Packet(au))]
                except av.error.FFmpegError as e:
                    print(f'access unit {units}: decode error: {e}')
                    decode_errors += 1
                    continue
            else:
                imgs = [None]
        else:
            continue
        for img in imgs:
            frames += 1
            if args.save and img is not None:
                cv2.imwrite(os.path.join(args.save, f'frame_{frames:05d}.jpg'), img)
            if frames % 25 == 0 or frames == 1:
                shape = f'{img.shape[1]}x{img.shape[0]}, ' if img is not None else ''
                lost = jdep.lost if pt == PT_JPEG else hdep.lost
                print(f'frame {frames}: {"JPEG" if pt == PT_JPEG else "H.264"} {shape}{size} bytes, '
                      f'{frames / max(time.time() - t0, 1e-3):.1f} fps, lost {lost}')
            if not args.no_window and img is not None:
                cv2.imshow('N6Pilot RTP', img)
                if cv2.waitKey(1) == 27:
                    args.count = frames
        if args.count and frames >= args.count:
            break
    if h264_out is not None:
        h264_out.close()
    ok = frames > 0
    if units or hdep.nal_types:
        names = {1: 'slice', 5: 'IDR', 6: 'SEI', 7: 'SPS', 8: 'PPS', 9: 'AUD'}
        nals = ', '.join(f'{names.get(t, t)} {n}' for t, n in sorted(hdep.nal_types.items()))
        print(f'H.264: {units} access units ({keyframes} with IDR), NAL units: {nals}; '
              f'{hdep.lost} packets lost, {hdep.bad_units} access units incomplete, {decode_errors} decode errors')
        ok = ok and decode_errors == 0
        if av is None and args.save_h264 and units:
            n, last = decode_file(args.save_h264)
            print(f'{args.save_h264}: {n} of {units} frames decode' +
                  (f' ({last.shape[1]}x{last.shape[0]})' if last is not None else ''))
            ok = ok and n == units
            if args.save and last is not None:
                cv2.imwrite(os.path.join(args.save, 'last.jpg'), last)
    else:
        print(f'{frames} frames, {jdep.lost} lost')
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
