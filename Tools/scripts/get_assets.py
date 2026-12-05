#!/usr/bin/env python3
"""Download the person-detection model and a few test images (not stored in git).

Model: ST Model Zoo st_yoloxn_d033_w025_256 (COCO person), taken from the last
stm32ai-modelzoo commit before the repo moved to ST Edge AI Model Explorer.
License: see the Model Zoo LICENSE for ST_pretrainedmodel_public_dataset.
Images: a few COCO val2017 images (people + one without people).

  python Tools/scripts/get_assets.py
"""
import os
import urllib.request

MZ = "https://media.githubusercontent.com/media/STMicroelectronics/stm32ai-modelzoo/1423c78953"
MODEL_PATH = ("object_detection/st_yoloxn/ST_pretrainedmodel_public_dataset/coco_2017_person/"
              "st_yoloxn_d033_w025_256/st_yoloxn_d033_w025_256_int8.tflite")
ASSETS = [
    (f"{MZ}/{MODEL_PATH}", "models/st_yoloxn_d033_w025_256/st_yoloxn_d033_w025_256_int8.tflite"),
] + [
    (f"http://images.cocodataset.org/val2017/{i}.jpg", f"test_images/{i}.jpg")
    for i in ("000000000785", "000000000872", "000000001000", "000000000139", "000000039769")
]


def main():
    for url, dst in ASSETS:
        if os.path.exists(dst) and os.path.getsize(dst) > 1024:
            print(f"have  {dst}")
            continue
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        print(f"fetch {dst}")
        urllib.request.urlretrieve(url, dst)
        if os.path.getsize(dst) < 1024:   # a Git LFS pointer instead of the file
            os.remove(dst)
            raise SystemExit(f"download failed (got a stub): {url}")


if __name__ == "__main__":
    main()
