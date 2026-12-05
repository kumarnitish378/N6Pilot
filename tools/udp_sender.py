#!/usr/bin/env python3
"""Stream frames to the N6 vision app over UDP and print the detections it sends back.

Sources:
  synthetic           white square moving over noise (no OpenCV needed); prints
                      the distance between the true square and the reported box
  <folder>            all .jpg/.png/.bmp images in the folder
  <video file>        any video OpenCV can open
  <number>            webcam index, e.g. 0

Examples:
  python tools/udp_sender.py --source synthetic
  python tools/udp_sender.py --source images/ --size 320x240 --fps 5 --show
  python tools/udp_sender.py --target 192.168.1.50 --source 0      # real board
"""
import argparse
import glob
import os
import socket
import struct
import time

import numpy as np

# Keep in sync with src/common/udp_proto.h
FRAME_MAGIC = int.from_bytes(b"N6FR", "little")
RESULT_MAGIC = int.from_bytes(b"N6RS", "little")
HDR = struct.Struct("<IIHHHHBBHI")  # 24 bytes
RES_HDR = struct.Struct("<IIHH")    # 12 bytes
RES_DET = struct.Struct("<6H")      # 12 bytes
MAX_PAYLOAD = 1400
PIX_RGB888 = 1


def frames_synthetic(w, h):
    rng = np.random.default_rng(0)
    sq = max(8, min(w, h) // 7)
    i = 0
    while True:
        img = rng.integers(0, 60, (h, w, 3), dtype=np.uint8)
        t = i * 0.05
        x = int((w - sq) * (0.5 + 0.45 * np.sin(t)))
        y = int((h - sq) * (0.5 + 0.45 * np.cos(0.7 * t)))
        img[y:y + sq, x:x + sq] = 255
        yield img, (x, y, sq, sq)
        i += 1


def frames_opencv(src, w, h):
    import cv2

    def prep(bgr):
        return cv2.cvtColor(cv2.resize(bgr, (w, h)), cv2.COLOR_BGR2RGB)

    if os.path.isdir(src):
        files = sorted(f for ext in ("*.jpg", "*.jpeg", "*.png", "*.bmp")
                       for f in glob.glob(os.path.join(src, ext)))
        if not files:
            raise SystemExit(f"no images in {src}")
        while True:  # loop the folder forever
            for f in files:
                img = cv2.imread(f)
                if img is not None:
                    yield prep(img), None
    else:
        cap = cv2.VideoCapture(int(src) if src.isdigit() else src)
        if not cap.isOpened():
            raise SystemExit(f"cannot open {src}")
        while True:
            ok, img = cap.read()
            if not ok:
                return
            yield prep(img), None


def send_frame(sock, addr, frame_id, img):
    h, w, _ = img.shape
    data = img.tobytes()
    total = len(data)
    count = (total + MAX_PAYLOAD - 1) // MAX_PAYLOAD
    for i in range(count):
        chunk = data[i * MAX_PAYLOAD:(i + 1) * MAX_PAYLOAD]
        sock.sendto(HDR.pack(FRAME_MAGIC, frame_id, i, count, w, h, PIX_RGB888, 0, len(chunk), total) + chunk, addr)


def poll_results(sock):
    """Return every result packet waiting on the socket as (frame_id, [dets])."""
    out = []
    while True:
        try:
            pkt, _ = sock.recvfrom(65536)
        except (BlockingIOError, ConnectionResetError):
            return out
        if len(pkt) < RES_HDR.size:
            continue
        magic, fid, n, _ = RES_HDR.unpack_from(pkt)
        if magic != RESULT_MAGIC or len(pkt) < RES_HDR.size + n * RES_DET.size:
            continue
        dets = []
        for i in range(n):
            cls, score, x, y, w, h = RES_DET.unpack_from(pkt, RES_HDR.size + i * RES_DET.size)
            dets.append({"cls": cls, "score": score / 1000.0, "box": (x, y, w, h)})
        out.append((fid, dets))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--target", default="127.0.0.1", help="IP of the app (PC or board)")
    ap.add_argument("--port", type=int, default=5000)
    ap.add_argument("--source", default="synthetic")
    ap.add_argument("--size", default="320x240", help="WxH sent (max 640x480)")
    ap.add_argument("--fps", type=float, default=10.0)
    ap.add_argument("--frames", type=int, default=0, help="0 = forever")
    ap.add_argument("--show", action="store_true", help="show sent frames with returned boxes (OpenCV)")
    args = ap.parse_args()

    w, h = (int(v) for v in args.size.lower().split("x"))
    if w * h > 640 * 480:
        raise SystemExit("frame too large: firmware FRAME_MAX_BYTES is 640x480x3")

    src = frames_synthetic(w, h) if args.source == "synthetic" else frames_opencv(args.source, w, h)
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("", 0))
    sock.setblocking(False)
    addr = (args.target, args.port)

    pending = {}   # frame_id -> (send time, truth box, image)
    latencies, errors = [], []
    sent = received = 0
    period = 1.0 / args.fps
    frame_id = int(time.time()) & 0xFFFF  # fresh ids each run
    cv2 = None
    if args.show:
        import cv2

    print(f"sending {w}x{h} RGB888 frames to {addr[0]}:{addr[1]} at {args.fps} fps (Ctrl+C to stop)")
    try:
        for img, truth in src:
            t_start = time.perf_counter()
            frame_id += 1
            send_frame(sock, addr, frame_id, img)
            pending[frame_id] = (t_start, truth, img if args.show else None)
            sent += 1

            # wait out the frame period while collecting results
            while True:
                for fid, dets in poll_results(sock):
                    if fid not in pending:
                        continue
                    t0, tbox, simg = pending.pop(fid)
                    received += 1
                    latencies.append((time.perf_counter() - t0) * 1000)
                    line = f"frame {fid}: {len(dets)} det"
                    for d in dets:
                        line += f" | cls={d['cls']} score={d['score']:.2f} box={d['box']}"
                    if tbox and dets:
                        bx, by, bw, bh = dets[0]["box"]
                        tx, ty, tw, th = tbox
                        err = np.hypot(bx + bw / 2 - (tx + tw / 2), by + bh / 2 - (ty + th / 2))
                        errors.append(err)
                        line += f" | centre error={err:.1f}px"
                    print(line)
                    if cv2 is not None and simg is not None:
                        vis = cv2.cvtColor(simg, cv2.COLOR_RGB2BGR)
                        for d in dets:
                            x, y, bw, bh = d["box"]
                            cv2.rectangle(vis, (x, y), (x + bw, y + bh), (0, 255, 0), 2)
                        cv2.imshow("udp_sender", vis)
                        if cv2.waitKey(1) & 0xFF == ord("q"):
                            raise KeyboardInterrupt
                if time.perf_counter() - t_start >= period:
                    break
                time.sleep(0.001)

            # forget frames that never got an answer
            for fid in [k for k, v in pending.items() if time.perf_counter() - v[0] > 2.0]:
                pending.pop(fid)

            if args.frames and sent >= args.frames:
                break
    except KeyboardInterrupt:
        pass

    print(f"\nsent={sent} results={received} lost={sent - received}")
    if latencies:
        print(f"round-trip latency: avg={np.mean(latencies):.1f} ms  max={np.max(latencies):.1f} ms")
    if errors:
        print(f"synthetic centre error: avg={np.mean(errors):.1f} px  max={np.max(errors):.1f} px")


if __name__ == "__main__":
    main()
