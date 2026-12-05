"""Reference model runner + ST YOLOX decoder in Python (numpy).

Used by nn_server.py (to run the model) and check_model.py (to decode independently
of the C code, so the two can be compared). The decode follows the ST Model Zoo
training/evaluation code: object_detection/tf/src/postprocessing/postprocess.py
(decode_yolo_predictions with the st_yoloxn default anchor [0.5, 0.5]).
"""
import numpy as np

DEFAULT_MODEL = "models/st_yoloxn_d033_w025_256/st_yoloxn_d033_w025_256_int8.tflite"


class TFLiteModel:
    def __init__(self, path, threads=4):
        from ai_edge_litert.interpreter import Interpreter
        self.it = Interpreter(model_path=path, num_threads=threads)
        self.it.allocate_tensors()
        self.inp = self.it.get_input_details()[0]
        _, self.h, self.w, self.c = self.inp["shape"]
        # Output order used everywhere (C side too): largest grid first.
        self.outs = sorted(self.it.get_output_details(), key=lambda d: d["shape"][1], reverse=True)
        self.out_floats = int(sum(np.prod(d["shape"]) for d in self.outs))

    def describe(self):
        lines = [f"input  {list(self.inp['shape'])} {self.inp['dtype'].__name__}"]
        lines += [f"output {list(d['shape'])} {d['dtype'].__name__}" for d in self.outs]
        lines.append(f"total output floats: {self.out_floats}")
        return "\n".join(lines)

    def run(self, rgb_u8):
        """rgb_u8: (H, W, 3) uint8 at the model's input size -> list of head arrays (H, W, C)."""
        x = rgb_u8[None, ...]
        if self.inp["dtype"] != np.uint8:
            scale, zp = self.inp["quantization"]
            x = (x.astype(np.float32) / 255.0) if scale == 0 else np.round(x / 255.0 / scale + zp)
            x = x.astype(self.inp["dtype"])
        self.it.set_tensor(self.inp["index"], x)
        self.it.invoke()
        heads = []
        for d in self.outs:
            o = self.it.get_tensor(d["index"])
            if o.dtype != np.float32:
                scale, zp = d["quantization"]
                o = (o.astype(np.float32) - zp) * scale
            heads.append(o[0])
        return heads


def _sigmoid(v):
    return 1.0 / (1.0 + np.exp(-v))


def decode_st_yolox(heads, conf=0.5, iou=0.5, anchor=(0.5, 0.5)):
    """heads: list of (H, W, 5+nc) raw logits -> list of (cls, score, x0, y0, x1, y1), normalised."""
    boxes, scores, classes = [], [], []
    for f in heads:
        gh, gw, attrs = f.shape
        nc = attrs - 5
        gy, gx = np.mgrid[0:gh, 0:gw]
        cx = (gx + _sigmoid(f[..., 0])) / gw
        cy = (gy + _sigmoid(f[..., 1])) / gh
        w = anchor[0] * np.exp(f[..., 2])
        h = anchor[1] * np.exp(f[..., 3])
        obj = _sigmoid(f[..., 4])
        logits = f[..., 5:]
        e = np.exp(logits - logits.max(axis=-1, keepdims=True))
        probs = e / e.sum(axis=-1, keepdims=True)
        cls = probs.argmax(axis=-1)
        score = obj * probs.max(axis=-1) if nc > 1 else obj
        boxes.append(np.stack([cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2], -1).reshape(-1, 4))
        scores.append(score.reshape(-1))
        classes.append(cls.reshape(-1))
    boxes, scores, classes = np.concatenate(boxes), np.concatenate(scores), np.concatenate(classes)
    keep = scores >= conf
    boxes, scores, classes = boxes[keep], scores[keep], classes[keep]

    out = []
    order = np.argsort(-scores, kind="stable")
    alive = np.ones(len(order), bool)
    for a in range(len(order)):
        if not alive[a]:
            continue
        i = order[a]
        out.append((int(classes[i]), float(scores[i]), *np.clip(boxes[i], 0, 1).tolist()))
        for b in range(a + 1, len(order)):
            j = order[b]
            if alive[b] and classes[j] == classes[i] and _iou(boxes[i], boxes[j]) > iou:
                alive[b] = False
    return out


def _iou(a, b):
    ix = min(a[2], b[2]) - max(a[0], b[0])
    iy = min(a[3], b[3]) - max(a[1], b[1])
    if ix <= 0 or iy <= 0:
        return 0.0
    inter = ix * iy
    return inter / ((a[2] - a[0]) * (a[3] - a[1]) + (b[2] - b[0]) * (b[3] - b[1]) - inter)
