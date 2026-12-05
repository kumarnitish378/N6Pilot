#!/usr/bin/env python3
"""Run the person detector on image files in pure Python and save annotated copies.

This is the independent reference for the C post-processing: send the same images
through the app with `udp_sender.py --source <folder> --size 256x256` and the boxes
should match the ones printed here (pixel coordinates at 256x256).

  python Tools/vision/check_model.py test_images
  python Tools/vision/check_model.py photo.jpg --conf 0.4 --out out/check
"""
import argparse
import glob
import os

import cv2
import numpy as np

from yolox_ref import DEFAULT_MODEL, TFLiteModel, decode_st_yolox


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("inputs", nargs="+", help="image files or folders")
    ap.add_argument("--model", default=DEFAULT_MODEL)
    ap.add_argument("--conf", type=float, default=0.5)
    ap.add_argument("--iou", type=float, default=0.5)
    ap.add_argument("--out", default="out/check")
    args = ap.parse_args()

    files = []
    for p in args.inputs:
        files += sorted(glob.glob(os.path.join(p, "*.jpg")) + glob.glob(os.path.join(p, "*.png"))) \
            if os.path.isdir(p) else [p]
    model = TFLiteModel(args.model)
    os.makedirs(args.out, exist_ok=True)

    for f in files:
        bgr = cv2.imread(f)
        if bgr is None:
            print(f"skip {f}: not an image")
            continue
        # same resize as udp_sender.py --size 256x256 (C side then copies 1:1)
        rgb = cv2.cvtColor(cv2.resize(bgr, (model.w, model.h)), cv2.COLOR_BGR2RGB)
        dets = decode_st_yolox(model.run(rgb), args.conf, args.iou)

        H, W = bgr.shape[:2]
        vis = bgr.copy()
        print(f"{os.path.basename(f)}: {len(dets)} person(s)")
        for cls, score, x0, y0, x1, y1 in dets:
            bx = (round(x0 * model.w), round(y0 * model.h), round((x1 - x0) * model.w), round((y1 - y0) * model.h))
            print(f"   score={score:.2f} box@{model.w}x{model.h}={bx}")
            cv2.rectangle(vis, (int(x0 * W), int(y0 * H)), (int(x1 * W), int(y1 * H)), (0, 255, 0), 2)
            cv2.putText(vis, f"{score:.2f}", (int(x0 * W), max(12, int(y0 * H) - 4)),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.5, (0, 255, 0), 1)
        cv2.imwrite(os.path.join(args.out, os.path.basename(f)), vis)
    print(f"annotated images in {args.out}")


if __name__ == "__main__":
    main()
