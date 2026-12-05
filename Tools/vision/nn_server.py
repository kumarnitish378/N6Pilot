#!/usr/bin/env python3
"""Inference server for NN_BACKEND_HOST_REF: runs the real .tflite model for the C app.

The app sends its NN input tensor (RGB888 at the model input size) as UDP chunks;
the server runs the model and replies with the raw float32 output heads,
concatenated largest grid first - the same layout the NPU backend will produce.
Post-processing is NOT done here: it stays in the C app (libraries/AP_ObjectDetect).

  python Tools/vision/nn_server.py
  python Tools/vision/nn_server.py --model models/other.tflite --port 5002
"""
import argparse
import os
import socket
import time

import numpy as np

import n6proto as P
from yolox_ref import DEFAULT_MODEL, TFLiteModel


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--model", default=DEFAULT_MODEL)
    ap.add_argument("--port", type=int, default=5002)
    ap.add_argument("--threads", type=int, default=4)
    args = ap.parse_args()

    if not os.path.exists(args.model):
        raise SystemExit(f"model not found: {args.model}\nrun: python Tools/scripts/get_assets.py")
    model = TFLiteModel(args.model, args.threads)
    print(f"model: {args.model}\n{model.describe()}")

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 8 * 1024 * 1024)
    sock.bind(("127.0.0.1", args.port))
    print(f"listening on UDP 127.0.0.1:{args.port}")

    reasm = P.Reassembler()
    n, t_sum = 0, 0.0
    while True:
        try:
            pkt, addr = sock.recvfrom(65536)
        except ConnectionResetError:   # Windows: ICMP from a closed client port
            continue
        done = reasm.feed(pkt, addr)
        if done is None:
            continue
        fid, w, h, fmt, data, peer = done
        if fmt != P.PIX_RGB888 or (w, h) != (model.w, model.h):
            print(f"ignored frame {fid}: {w}x{h} fmt={fmt}, model wants {model.w}x{model.h} RGB888")
            continue

        t0 = time.perf_counter()
        heads = model.run(np.frombuffer(data, np.uint8).reshape(h, w, 3))
        t_sum += time.perf_counter() - t0
        out = np.concatenate([o.astype("<f4").ravel() for o in heads]).tobytes()
        P.send_chunked(sock, peer, fid, len(out) // 4, 1, P.PIX_F32, out)

        n += 1
        if n % 100 == 0:
            print(f"inferences={n} avg={t_sum / 100 * 1000:.2f} ms (PC CPU) dropped={reasm.dropped}")
            t_sum = 0.0


if __name__ == "__main__":
    main()
