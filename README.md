# STM32N6 Vision App — PC-first development

An edge-AI **person detection** application for the **STM32N6570-DK** (Cortex-M55 +
Neural-ART NPU), structured so it can be developed and tested **on a PC before the board
is available**.

Every hardware-dependent part — camera, display, NPU — sits behind a compile-time macro.
On the PC, the camera is replaced by frames streamed over **UDP**, the LCD by a **UDP
viewer window**, and the NPU by the **real model running in a small Python server**. The
application logic in between (pre-processing, YOLOX decoding + NMS, drawing, result
reporting) is the same C code that will run on the board.

```
 PC                                   App (PC build today, STM32N6 later)
┌──────────────────┐  frames (UDP)   ┌──────────────────────────────────────────────┐
│ udp_sender.py    │ ──────────────▶ │ frame_source → preprocess → nn_run ─────┐    │
│ (images / video /│                 │ postprocess ◀───────────────────────────┤    │
│  webcam/synthetic│ ◀────────────── │ → draw → display_present                │    │
└──────────────────┘  results (UDP)  └──────────────┼──────────────────────────┼────┘
┌──────────────────┐       framebuffer (UDP)        │     input tensor ▲  ▼ raw outputs
│ display_viewer.py│ ◀──────────────────────────────┘     ┌────────────┴──────────┐
└──────────────────┘                                      │ nn_server.py (.tflite)│
                                                          │ = NPU stand-in        │
                                                          └───────────────────────┘
```

---

## Model

**`st_yoloxn_d033_w025_256`** from the ST Model Zoo — single-class person detector
(COCO-person), int8, 256×256×3 input.

| | |
|---|---|
| ST reference on STM32N6570-DK | **9.42 ms / inference (106 fps)**, 624 KB activations, 885 KB weights |
| Accuracy (COCO-person) | mAP 44 (ST Model Zoo, W4A8 variant 44.4) |
| Input | 256×256 RGB uint8, stretched ("fit") as in training; 1/255 scaling is inside the model |
| Output | 3 float32 heads `[H,W,6]` for strides 8/16/32 (32×32, 16×16, 8×8): `tx, ty, tw, th, obj, cls` |
| Decode | `cx=(col+σ(tx))/W`, `cy=(row+σ(ty))/H`, `w=0.5·e^tw`, `h=0.5·e^th`, `score=σ(obj)`; NMS IoU 0.5; conf ≥ 0.5 |

The decode follows ST's training/evaluation code (`stm32ai-modelzoo-services`,
`object_detection/tf/src/postprocessing/postprocess.py`, default st_yoloxn anchor
`[0.5, 0.5]` on every level). ST's MPU demo script uses different per-level anchors; the
model's outputs (same `tw` range on all three levels) confirm the training-code version.

The model and test images are **not in git** — download them with
`python tools/get_assets.py`. The GitHub `stm32ai-modelzoo` repo was deprecated on
2026-11-30 in favour of [ST Edge AI Model Explorer](https://edgeai.st.com/model-explorer/models);
the script fetches the file from the repo's last full commit.

**Verified:** the C post-processing ([src/app/postprocess.c](src/app/postprocess.c)) gives
box-for-box identical results to the independent Python reference
([tools/yolox_ref.py](tools/yolox_ref.py)) on all 5 test images (11, 9, 2, 16 and 1
detections), including tie-breaking between equal scores.

---

## Project structure

```
Stm32n6_projects/
├── README.md
├── CMakeLists.txt                  # PC (host) build
├── build_host.bat                  # one-step PC build with Visual Studio
├── config/
│   ├── app_config.h                # ALL macro switches, sizes, ports
│   └── model_config.h              # per-model input size, output layout, thresholds
├── src/
│   ├── app/
│   │   ├── main.c                  # app_run(): the main loop (PC + board)
│   │   ├── pipeline.c/.h           # preprocess, draw, encode results
│   │   ├── postprocess.c           # ✅ YOLOX decode + NMS (and stub decoder)
│   │   └── gfx.c/.h                # RGB565 drawing (DMA2D candidate on board)
│   ├── common/
│   │   ├── udp_proto.h             # UDP wire format (shared with tools/*.py)
│   │   └── udp_chunk.c/.h          # send in chunks / reassemble
│   ├── frame_source/
│   │   ├── frame_source.h          # common input interface
│   │   ├── frame_source_udp.c      # ✅ UDP frames
│   │   └── frame_source_camera.c   # ⏳ TODO(board): MIPI CSI-2 + ISP + DCMIPP
│   ├── display/
│   │   ├── display_sink.h          # common output interface
│   │   ├── display_udp.c           # ✅ framebuffer → display_viewer.py
│   │   ├── display_none.c          # ✅ no image output
│   │   └── display_lcd.c           # ⏳ TODO(board): LTDC 800x480 LCD
│   ├── nn/
│   │   ├── nn_backend.h            # common inference interface
│   │   ├── nn_host_ref.c           # ✅ real model via tools/nn_server.py
│   │   ├── nn_stub.c               # ✅ fake detector (no model needed)
│   │   └── nn_npu.c                # ⏳ TODO(board): Neural-ART NPU (ST Edge AI)
│   └── platform/
│       ├── platform.h, net_udp.h   # time + UDP socket abstraction
│       └── host/                   # ✅ Windows/Linux implementations
├── tools/
│   ├── get_assets.py               # downloads model + test images
│   ├── nn_server.py                # runs the .tflite for NN_BACKEND_HOST_REF
│   ├── check_model.py              # pure-Python reference detection on images
│   ├── yolox_ref.py                # model runner + reference YOLOX decoder
│   ├── udp_sender.py               # sends frames, prints/visualises results
│   ├── display_viewer.py           # shows the app's display output
│   ├── n6proto.py                  # UDP protocol helpers for the tools
│   └── requirements.txt
├── model/                          # models (downloaded, git-ignored)
├── test_images/                    # test images (downloaded, git-ignored)
└── board/                          # STM32CubeIDE project goes here (later)
```

✅ works now  ⏳ placeholder — selecting it gives a clear `#error` until implemented.

---

## Macro switches

Defined in [config/app_config.h](config/app_config.h); override from the build system.

| Macro | Values | PC build | Board build |
|---|---|---|---|
| `FRAME_SOURCE` | `FRAME_SRC_UDP`, `FRAME_SRC_CAMERA` | UDP | UDP or CAMERA |
| `DISPLAY_SINK` | `DISPLAY_UDP`, `DISPLAY_NONE`, `DISPLAY_LCD` | UDP / NONE | any |
| `NN_BACKEND` | `NN_BACKEND_HOST_REF`, `NN_BACKEND_STUB`, `NN_BACKEND_NPU` | HOST_REF (default) / STUB | NPU / STUB |
| `NN_MODEL` | `MODEL_ST_YOLOXN_256`, `MODEL_STUB_BRIGHTEST` | follows `NN_BACKEND` | follows `NN_BACKEND` |
| `APP_MAX_FRAMES` | `0` = forever, or N | | |
| `UDP_DISPLAY_HOST` | IP of the PC running the viewer | `"127.0.0.1"` | your PC's IP |
| `UDP_FRAME_PORT`, `UDP_DISPLAY_PORT`, `NN_SERVER_PORT` | 5000, 5001, 5002 | | |

Invalid combinations for the PC build (camera, LCD, NPU) stop the build with an `#error`.
Model-specific values (input size, output size, thresholds, YOLOX strides/anchor) are in
[config/model_config.h](config/model_config.h).

---

## What can be tested where

| Part | On the PC (now) | Needs the real board |
|---|---|---|
| **Camera** | UDP frames in the same format the camera pipeline will deliver | Sensor driver, MIPI CSI-2, ISP tuning |
| **Display** | Drawing into the RGB565 framebuffer, shown by `display_viewer.py` | LTDC timing, DMA2D, touch, tearing |
| **NPU** | Real model outputs via `nn_server.py` → real C post-processing. NPU timing from ST's published numbers / Developer Cloud | Actual timing inside the full app |
| **Boot flow** | Build, sign FSBL (offline), flash layout, programming scripts | First real boot, external memory setup |

---

## Build and run on the PC

### 1. Install tools (one time)

- **Visual Studio 2026** (Community or Build Tools) with the *Desktop development with C++*
  workload. It includes the MSVC compiler, CMake and Ninja — nothing else to install.
  (Any other C compiler + CMake ≥ 3.20 also works, e.g. MinGW-w64.)
- **Python** 3.10+ with `numpy`, `opencv-python` and `ai-edge-litert` (TFLite runtime):
  ```powershell
  python -m venv .venv
  .\.venv\Scripts\Activate.ps1
  pip install -r tools/requirements.txt
  python tools/get_assets.py          # model + test images
  ```

### 2. Build

```powershell
.\build_host.bat                                   # real model (NN_BACKEND=HOST_REF)
.\build_host.bat -DNN_BACKEND=STUB                 # stub detector, no model needed
.\build_host.bat -DDISPLAY_SINK=NONE -DAPP_MAX_FRAMES=300
```

Switches are stored in the CMake cache (`build\`), so pass them again to change back.
From a *Developer PowerShell for VS* you can also run CMake directly:
```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### 3. Run (four terminals)

```powershell
python tools/nn_server.py                  # 1. the "NPU"  (skip with NN_BACKEND=STUB)
.\build\n6_app_host.exe                    # 2. the app
python tools/display_viewer.py             # 3. the "LCD"
python tools/udp_sender.py --source test_images --fps 2     # 4. the "camera"
```

Other sources:
```powershell
python tools/udp_sender.py --source 0                 # webcam
python tools/udp_sender.py --source video.mp4 --size 640x480
python tools/udp_sender.py --source synthetic         # moving square (for the stub)
```
`--show` on the sender draws the returned boxes on the frames it sent.
No GUI? `python tools/display_viewer.py --save out` writes PNGs instead of a window.

### 4. Check against the Python reference

```powershell
python tools/check_model.py test_images               # annotated copies in out\check
python tools/udp_sender.py --source test_images --size 256x256 --fps 2 --frames 5
```
At 256×256 the app's pre-processing is a 1:1 copy, so the boxes printed by both should
be identical.

### Measured on the PC

Real model, 640×480 and 320×240 input, 60 frames each at 5 fps: 0 lost, 0 dropped.
```
nn_server.py:  inferences=200 avg=3.16 ms (PC CPU)
app:           pre=0.06 nn=3.7 post=0.01 display=2.3 ms      (nn = UDP round trip to the server)
sender:        round-trip latency avg 8–12 ms
```
PC timings say nothing about the N6; use ST's 9.42 ms NPU figure for planning.

---

## UDP protocol

Defined in [src/common/udp_proto.h](src/common/udp_proto.h); little-endian.

**Frame chunk** — PC → app (5000), app → viewer (5001), app ↔ nn_server (5002):

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `"N6FR"` |
| 4 | 4 | frame_id |
| 8 | 2 | chunk_idx |
| 10 | 2 | chunk_count |
| 12 | 2 | width (element count for F32) |
| 14 | 2 | height (1 for F32) |
| 16 | 1 | fmt (1 = RGB888, 2 = RGB565, 3 = GRAY8, 4 = float32 tensor) |
| 17 | 1 | reserved |
| 18 | 2 | payload_len |
| 20 | 4 | total_len |
| 24 | … | payload (chunk `i` starts at byte `i × 1400` of the frame) |

A frame with any missing chunk is **dropped**, never waited for. Ids within 16 of the last
completed frame are treated as late duplicates.

**Result packet** — app → sender of the frame: header `"N6RS"`, frame_id, count, then
per detection six `u16`: class, score×1000, x, y, w, h (pixels of the sent frame).

**NN server** — app sends the NN input tensor (RGB888, 256×256); the server replies with
the same frame_id, fmt 4, the three output heads concatenated largest grid first
(8064 floats).

---

## Roadmap

**Now — PC only**
- [x] Macro-switched structure, UDP frame source, UDP display, stub NN
- [x] Person detection model from the ST Model Zoo (st_yoloxn 256)
- [x] `nn_host_ref.c` + `nn_server.py`; YOLOX decode + NMS in C, verified against Python
- [ ] Text labels / FPS overlay in `gfx.c`
- [ ] Generate the NPU code with ST Edge AI Core (`stedgeai generate --target stm32n6 --st-neural-art`)
      and check memory placement
- [ ] Cross-compile `src/` for Cortex-M55 (Arm GCC / STM32CubeCLT) to catch target issues early

**When the board arrives** — bring up one real part at a time:
1. CubeIDE project in `board/` reusing `src/` and `config/`; implement `net_udp.h` on the
   CubeN6 network stack and `platform.h` with HAL ticks
2. `NN_BACKEND_NPU` + `FRAME_SRC_UDP` + `DISPLAY_UDP` → proves NPU + Ethernet
   (`nn_npu.c` must deliver the outputs in the same order: 32×32, 16×16, 8×8)
3. `FRAME_SRC_CAMERA` → proves the camera pipeline
4. `DISPLAY_LCD` → proves the display
5. Flash boot: signed FSBL + application in external Octo-SPI flash

---

## Board reference — STM32N6570-DK

- MCU: STM32N657X0H3Q — Cortex-M55 @ 800 MHz, Neural-ART NPU, ~4.2 MB SRAM, **no internal flash**
- External memory: Octo-SPI NOR flash (code + weights), Hexadeca-SPI PSRAM (buffers)
- 5" 800×480 touch LCD, MIPI CSI-2 camera module, Gigabit Ethernet, USB-C, microSD, audio
- On-board STLINK-V3EC debugger; BOOT switches select dev boot (RAM) or flash boot
- Software: STM32CubeN6, STM32CubeIDE/MX, STM32CubeProgrammer, ST Edge AI Core, ST Edge AI Model Explorer

Check exact specs against ST's user manual for the board.
