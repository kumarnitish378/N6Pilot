#!/usr/bin/env python3
"""Show the app's display output (DISPLAY_SINK=DISPLAY_UDP) on the PC.

Receives the RGB565 framebuffer chunks (udp_proto.h format) and shows them in a
window - this stands in for the board's 800x480 LCD.

  python Tools/vision/display_viewer.py                 # window, press q to quit
  python Tools/vision/display_viewer.py --save out/     # save every Nth frame as PNG instead
"""
import argparse
import os
import socket

import numpy as np

import n6proto as P


def rgb565_to_bgr(buf, w, h):
    v = np.frombuffer(buf, dtype="<u2").reshape(h, w)
    r = ((v >> 11) & 0x1F).astype(np.uint8) << 3
    g = ((v >> 5) & 0x3F).astype(np.uint8) << 2
    b = (v & 0x1F).astype(np.uint8) << 3
    return np.dstack([b, g, r])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", type=int, default=5001)
    ap.add_argument("--save", help="folder to save PNGs instead of showing a window")
    ap.add_argument("--every", type=int, default=10, help="with --save: keep every Nth frame")
    args = ap.parse_args()

    import cv2
    if args.save:
        os.makedirs(args.save, exist_ok=True)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 8 * 1024 * 1024)
    sock.bind(("", args.port))
    print(f"listening for display frames on UDP {args.port}")

    reasm = P.Reassembler()
    shown = 0
    while True:
        try:
            pkt, addr = sock.recvfrom(65536)
        except ConnectionResetError:
            continue
        done = reasm.feed(pkt, addr)
        if done is None:
            continue
        fid, w, h, fmt, data, _ = done
        if fmt != P.PIX_RGB565:
            continue
        img = rgb565_to_bgr(data, w, h)
        shown += 1
        if args.save:
            if shown % args.every == 0:
                cv2.imwrite(os.path.join(args.save, f"frame_{fid:08d}.png"), img)
                print(f"saved frame {fid} (shown={shown} dropped={reasm.dropped})")
        else:
            cv2.imshow("N6 display (UDP)", img)
            if cv2.waitKey(1) & 0xFF == ord("q"):
                break


if __name__ == "__main__":
    main()
