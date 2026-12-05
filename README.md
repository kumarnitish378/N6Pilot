# STM32N6 Vision App — PC-first development

An edge-AI vision application for the **STM32N6570-DK** (Cortex-M55 + Neural-ART NPU),
structured so it can be developed and tested **on a PC before the board is available**.

Every hardware-dependent part — camera, display, NPU — sits behind a compile-time macro.
On the PC, the camera is replaced by frames streamed over **UDP**, the LCD by a **UDP
viewer window**, and the NPU by a **stub or reference model**. The application logic in
between (pre-processing, post-processing, drawing, result reporting) is the same code
that will run on the board.

```
 PC                                   App (PC build today, STM32N6 later)
┌──────────────────┐  frames (UDP)   ┌──────────────────────────────────────────────┐
│ udp_sender.py    │ ──────────────▶ │ frame_source → preprocess → nn_run →         │
│ (images / video /│                 │ postprocess → draw → display_present         │
│  webcam/synthetic│ ◀────────────── │                    │                         │
└──────────────────┘  results (UDP)  └────────────────────┼─────────────────────────┘
┌──────────────────┐                                      │ framebuffer (UDP)
│ display_viewer.py│ ◀────────────────────────────────────┘
└──────────────────┘
```

---

## Project structure

```
Stm32n6_projects/
├── README.md
├── CMakeLists.txt                  # PC (host) build
├── build_host.bat                  # one-step PC build with Visual Studio
├── config/
│   └── app_config.h                # ALL macro switches, sizes, ports
├── src/
│   ├── app/
│   │   ├── main.c                  # app_run(): the main loop (PC + board)
│   │   ├── pipeline.c/.h           # preprocess, postprocess, draw, encode results
│   │   └── gfx.c/.h                # RGB565 drawing (DMA2D candidate on board)
│   ├── common/
│   │   └── udp_proto.h             # UDP wire format (shared with tools/*.py)
│   ├── frame_source/
│   │   ├── frame_source.h          # common input interface
│   │   ├── frame_source_udp.c      # ✅ UDP frames, chunk reassembly
│   │   └── frame_source_camera.c   # ⏳ TODO(board): MIPI CSI-2 + ISP + DCMIPP
│   ├── display/
│   │   ├── display_sink.h          # common output interface
│   │   ├── display_udp.c           # ✅ framebuffer → display_viewer.py
│   │   ├── display_none.c          # ✅ no image output
│   │   └── display_lcd.c           # ⏳ TODO(board): LTDC 800x480 LCD
│   ├── nn/
│   │   ├── nn_backend.h            # common inference interface
│   │   ├── nn_stub.c               # ✅ fake detector (no model needed)
│   │   ├── nn_host_ref.c           # ⏳ TODO: real model on the PC
│   │   └── nn_npu.c                # ⏳ TODO(board): Neural-ART NPU (ST Edge AI)
│   └── platform/
│       ├── platform.h, net_udp.h   # time + UDP socket abstraction
│       └── host/                   # ✅ Windows/Linux implementations
├── tools/
│   ├── udp_sender.py               # sends frames, prints/visualises results
│   ├── display_viewer.py           # shows the app's display output
│   └── requirements.txt
├── model/                          # trained / quantized models go here
└── board/                          # STM32CubeIDE project goes here (later)
```

✅ works now  ⏳ placeholder — selecting it gives a clear `#error` until implemented.

---

## Macro switches

All defined in [config/app_config.h](config/app_config.h). Override from the build system.

| Macro | Values | PC build | Board build |
|---|---|---|---|
| `FRAME_SOURCE` | `FRAME_SRC_UDP`, `FRAME_SRC_CAMERA` | UDP | UDP or CAMERA |
| `DISPLAY_SINK` | `DISPLAY_UDP`, `DISPLAY_NONE`, `DISPLAY_LCD` | UDP / NONE | any |
| `NN_BACKEND` | `NN_BACKEND_STUB`, `NN_BACKEND_HOST_REF`, `NN_BACKEND_NPU` | STUB / HOST_REF | STUB / NPU |
| `APP_MAX_FRAMES` | `0` = forever, or N | | |
| `UDP_DISPLAY_HOST` | IP of the PC running the viewer | `"127.0.0.1"` | your PC's IP |

Invalid combinations for the PC build (camera, LCD, NPU) stop the build with an `#error`.

Other settings in the same file: model input size (`NN_IN_W/H/C`, default 224×224×3),
max frame size (640×480), display size (800×480), score threshold, UDP ports.

---

## What can be tested where

| Part | On the PC (now) | Needs the real board |
|---|---|---|
| **Camera** | UDP frames in the same format the camera pipeline will deliver | Sensor driver, MIPI CSI-2, ISP tuning |
| **Display** | Drawing into the RGB565 framebuffer, shown by `display_viewer.py` | LTDC timing, DMA2D, touch, tearing |
| **NPU** | Stub now; reference model later (`NN_BACKEND_HOST_REF`). Real NPU timing via ST Edge AI Developer Cloud | Actual timing inside the full app |
| **Boot flow** | Build, sign FSBL (offline), flash layout, programming scripts | First real boot, external memory setup |

---

## Build and run on the PC

### 1. Install tools (one time)

- **Visual Studio 2026** (Community or Build Tools) with the *Desktop development with C++*
  workload. It includes the MSVC compiler, CMake and Ninja — nothing else to install.
  (Any other C compiler + CMake ≥ 3.20 also works, e.g. MinGW-w64.)
- **Python** 3.10+ with `numpy` and `opencv-python`:
  ```powershell
  python -m venv .venv
  .\.venv\Scripts\Activate.ps1
  pip install -r tools/requirements.txt
  ```

### 2. Build

```powershell
.\build_host.bat                                   # finds Visual Studio, configures, builds
.\build_host.bat -DDISPLAY_SINK=NONE -DAPP_MAX_FRAMES=300   # change a switch
```

The script sets up the MSVC environment and runs CMake + Ninja into `build\`. From a
*Developer PowerShell for VS* you can also run CMake directly:
```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### 3. Run (three terminals)

```powershell
# 1. the app
.\build\n6_app_host.exe

# 2. the "LCD"
python tools/display_viewer.py

# 3. the "camera"
python tools/udp_sender.py --source synthetic
```

With `--source synthetic`, a white square moves over a noisy background. The stub
detector reports the brightest grid cell, so the green box should follow the square,
and the sender prints the centre error and round-trip latency.

Other sources:
```powershell
python tools/udp_sender.py --source path\to\images\ --size 320x240 --fps 5 --show
python tools/udp_sender.py --source video.mp4
python tools/udp_sender.py --source 0                 # webcam
```

The app prints timing every 30 frames. Measured on the PC with the stub model:
```
frames=60 fps=19.3 | pre=0.13 nn=0.02 post=0.00 display=5.49 ms | dropped=0
```
and the sender reports, for 100 synthetic frames at 20 fps:
```
sent=100 results=100 lost=0
round-trip latency: avg=7.2 ms  max=14.8 ms
synthetic centre error: avg=16.3 px  max=25.9 px
```
The centre error is expected: the stub only knows which of 7×7 grid cells is brightest
(one cell ≈ 46 px wide at 320×240), so its box is off by up to half a cell. A real model
replaces this.

No GUI? `python tools/display_viewer.py --save out` writes PNGs instead of opening a window.

---

## UDP protocol

Defined in [src/common/udp_proto.h](src/common/udp_proto.h); little-endian.

**Frame chunk** — PC → app on port 5000 (and app → viewer on port 5001):

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `"N6FR"` |
| 4 | 4 | frame_id |
| 8 | 2 | chunk_idx |
| 10 | 2 | chunk_count |
| 12 | 2 | width |
| 14 | 2 | height |
| 16 | 1 | fmt (1 = RGB888, 2 = RGB565, 3 = GRAY8) |
| 17 | 1 | reserved |
| 18 | 2 | payload_len |
| 20 | 4 | total_len |
| 24 | … | payload (chunk `i` starts at byte `i × 1400` of the frame) |

A frame with any missing chunk is **dropped**, never waited for.

**Result packet** — app → sender of the frame: header `"N6RS"`, frame_id, count, then
per detection six `u16`: class, score×1000, x, y, w, h (pixels of the sent frame).

---

## Roadmap

**Now — PC only**
- [x] Macro-switched structure, UDP frame source, UDP display, stub NN
- [ ] Choose the model (e.g. person detection from the ST Model Zoo)
- [ ] Benchmark it on the **ST Edge AI Developer Cloud** (real N6 timing + memory)
- [ ] `nn_host_ref.c`: run the real model on the PC; real post-processing in `pipeline.c`
- [ ] Text labels / FPS overlay in `gfx.c`

**When the board arrives** — bring up one real part at a time:
1. CubeIDE project in `board/` reusing `src/` and `config/`; implement `net_udp.h` on the
   CubeN6 network stack and `platform.h` with HAL ticks
2. `NN_BACKEND_NPU` + `FRAME_SRC_UDP` + `DISPLAY_UDP` → proves NPU + Ethernet
3. `FRAME_SRC_CAMERA` → proves the camera pipeline
4. `DISPLAY_LCD` → proves the display
5. Flash boot: signed FSBL + application in external Octo-SPI flash

---

## Board reference — STM32N6570-DK

- MCU: STM32N657X0H3Q — Cortex-M55 @ 800 MHz, Neural-ART NPU, ~4.2 MB SRAM, **no internal flash**
- External memory: Octo-SPI NOR flash (code + weights), Hexadeca-SPI PSRAM (buffers)
- 5" 800×480 touch LCD, MIPI CSI-2 camera module, Gigabit Ethernet, USB-C, microSD, audio
- On-board STLINK-V3EC debugger; BOOT switches select dev boot (RAM) or flash boot
- Software: STM32CubeN6, STM32CubeIDE/MX, STM32CubeProgrammer, ST Edge AI Core, ST Model Zoo

Check exact specs against ST's user manual for the board.
