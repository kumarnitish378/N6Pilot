# N6Pilot

[![build](https://github.com/kumarnitish378/N6Pilot/actions/workflows/build.yml/badge.svg)](https://github.com/kumarnitish378/N6Pilot/actions/workflows/build.yml)

Open-source firmware framework for **STM32N6** vision applications (Cortex-M55 +
Neural-ART NPU). Write an application once, run it on your PC (SITL), then build
it for the board.

- **C++17, no vendor HAL**: hardware is reached through `NP_HAL` and CMSIS headers only
- **waf build**: `./waf configure --board ...`, `./waf objectfollow`, `--enable-*/--disable-*`
- **Ubuntu and Windows**, with the same commands on both
- **Accelerator first**: DCMIPP writes the NPU input straight into NPU SRAM, asynchronous
  Neural-ART inference, DMA2D blits overlapping the NPU, the JPEG codec and the VENC H.264
  encoder fed by DMA / bus mastering, GPDMA on the serial ports
- **FreeRTOS** on the board, host threads in SITL, behind one thread API
- **MAVLink** (serial and UDP) and **DroneCAN** (FDCAN), so a board can sit next to a flight
  controller as a smart camera, or guide it (ObjectFollow)
- **Ethernet** (RGMII, lwIP) and **RTP video** (JPEG, H.264)
- **SD card**: FAT / exFAT files (FatFs) on the microSD slot, a folder or disk image in SITL
- **GPLv3**

> Status: every application runs in SITL on a PC (detection with a real ST Model Zoo
> network, tracking and following against a MAVLink peer, RTP video into a viewer).
> The STM32N6570-DK build compiles and links, also with a real network on the
> Neural-ART NPU and with the H.264 encoder. All board drivers are written from the
> reference manual but **none has run on a board yet**. See [Status](#status).

## Layout

```
N6Pilot/
├── PersonDetect/            app: camera → NPU → boxes on the LCD, MAVLink, DroneCAN
├── ObjectFollow/            app: detect → track → guide a multicopter after one object
├── VideoStream/             app: camera → JPEG / H.264 → RTP over UDP
├── libraries/
│   ├── NP_HAL/              hardware abstraction: Console, Scheduler, Util, Network, CANIface, GFX2D, BlockDevice
│   ├── NP_HAL_SITL/         HAL for the PC (Windows / Linux)
│   ├── NP_HAL_N6/           HAL for STM32N6: startup, linker scripts, hwdef/<board>/hwdef.dat
│   ├── NP_Camera/           frontend + backends: UDP, TestPattern, DCMIPP
│   ├── NP_NPU/              frontend + backends: SITL (nn_server.py), Stub, NeuralART
│   ├── NP_ObjectDetect/     model table, YOLOX / stub decoders, NMS
│   ├── NP_Tracker/          multi-object tracker (Kalman + IoU), follow controller
│   ├── NP_JPEG/             JPEG encoder: software and the N6 JPEG codec
│   ├── NP_VideoEncoder/     H.264 (N6 VENC; software encoder in SITL)
│   ├── NP_RTP/              RTP: JPEG (RFC 2435), H.264 (RFC 6184), SDP
│   ├── NP_Filesystem/       files on the SD card (FatFs in fatfs/; a host folder in SITL)
│   ├── NP_SerialManager/    which protocol runs on which serial port
│   ├── NP_Display/          RGB565 framebuffer + backends: UDP, LTDC
│   ├── NP_FrameLink/        images / tensors over UDP
│   ├── NP_Common/ NP_Math/  shared macros and math
│   ├── GCS_MAVLink/         MAVLink v2 (headers generated from modules/mavlink)
│   └── NP_DroneCAN/         DroneCAN node (libcanard + generated serializers)
├── Tools/
│   ├── n6waf/               waf extensions: boards, build options, code generators
│   ├── environment_install/ install-prereqs-ubuntu.sh, install-prereqs-windows.ps1
│   ├── vision/              PC side of SITL: udp_sender, display_viewer, nn_server, check_model
│   ├── model/               model workflow: train → test → convert → deploy
│   └── scripts/             get_assets.py, get_venc.py, get_minih264.py, uploader_n6.py
├── modules/                 git submodules: waf, CMSIS_6, cmsis-device-n6, FreeRTOS-Kernel, lwip, mavlink, pymavlink, DroneCAN/*
├── waf, waf.bat, wscript
└── COPYING.txt              GPLv3
```

### Conventions

- Each library has a frontend class (`NP_Camera`), a backend base (`NP_Camera_Backend`) and
  backends (`NP_Camera_UDP`). Features are switched on in `*_config.h` with
  `NP_<LIB>_<FEATURE>_ENABLED`.
- Code reaches hardware only through `extern const NP_HAL::HAL& hal;`, as in `hal.console->printf()`,
  `hal.gfx->blit_scaled()` and `hal.util->cache_clean()`.
- Members are written `_like_this`, methods `like_this()`, and classes use `CLASS_NO_COPY`.
- There are no exceptions and no RTTI. Nothing uses the heap after init: backends are placed in static storage.
- Threads: `hal.scheduler->thread_create(fn, arg, "name", stack_bytes, Priority::LOW)`; `setup()` and
  `loop()` run in the `main` thread. Shared data is guarded with `NP_HAL::Semaphore` and
  `WITH_SEMAPHORE(sem)`; an interrupt handler wakes a thread with `NP_HAL::BinarySemaphore::signal_ISR()`.
  The board runs FreeRTOS, SITL runs host threads, with the same API.
- Large buffers go into memory regions by attribute: `HAL_NPU_RAM_SECTION` (NPU SRAM),
  `HAL_EXT_RAM_SECTION` (PSRAM), and the non-cacheable `HAL_NOCACHE_SECTION` (SRAM) and
  `HAL_EXT_NOCACHE_SECTION` (PSRAM) for memory that bus masters own. Buffers are aligned to
  `HAL_CACHE_LINE_SIZE`.

## Getting started

```bash
git clone --recurse-submodules https://github.com/<you>/N6Pilot.git
cd N6Pilot
```

Install the toolchains once. This installs host GCC 11+ and Arm GNU Toolchain 15.2 (`arm-none-eabi`), plus Python packages:

| Ubuntu | Windows (PowerShell) |
|---|---|
| `Tools/environment_install/install-prereqs-ubuntu.sh` | `Tools\environment_install\install-prereqs-windows.ps1` |

No IDE is needed. On Windows, write `python waf` (or `waf.bat`) where these docs write `./waf`.

### Build

```bash
./waf list_boards                     # sitl N6570-DK
./waf configure --board sitl
./waf bin                             # all apps -> build/sitl/bin/
./waf persondetect                    # one app: persondetect, objectfollow, videostream

./waf configure --board N6570-DK
./waf objectfollow                    # -> build/N6570-DK/bin/objectfollow.elf / .bin
./waf objectfollow --upload --upload-port COM5     # ROM bootloader over UART
```

Configure options:

| Option | Effect |
|---|---|
| `--debug` | `-O0 -g` |
| `--define NAME=VALUE` | extra define, e.g. `--define NP_NPU_SITL_PORT=5102` |
| `--enable-X` / `--disable-X` | features: `camera-udp`, `camera-testpattern`, `camera-dcmipp`, `display-udp`, `display-ltdc`, `npu-sitl`, `npu-stub`, `npu-neuralart`, `venc`, `swh264`, `mavlink`, `dronecan` (`./waf --help`) |
| `--npu-model`, `--npu-runtime` | network and runtime for `--enable-npu-neuralart` |
| `--venc-path` | H.264 encoder library for `--enable-venc` (default `modules/VideoEncoder`) |
| `--minih264-path` | software H.264 encoder for `--enable-swh264`, SITL (default `modules/minih264`) |

Board defaults live in `libraries/NP_HAL_N6/hwdef/<board>/hwdef.dat`. To add a board, add a folder there.
Board driver settings (pins, PSRAM mode registers, clock option) have defaults in
`libraries/NP_HAL_N6/board_config.h`; `hwdef.dat` overrides them with `define NAME VALUE`.

At boot the board prints a report on the console (ST-LINK virtual COM port, 115200 8N1).
The format looks like this (illustration, not a capture from a board):

```
N6Pilot on N6570-DK
clocks : PLL1, CPU 600 MHz, HCLK 200 MHz
npu ram: ok, 1792 KiB
psram  : ok, 32 MiB, read dummy cycles 6 (6..7 work)
flash  : ok, octal DTR, read dummy cycles 20
npu    : ok, 400 MHz
rtos   : FreeRTOS V11.3.3, 96 KiB for thread stacks
```

Memory map on the board:

| Region | Address | Use |
|---|---|---|
| AXISRAM2 | 0x34180400, 479 KiB | code (loaded by the boot ROM) |
| AXISRAM2 top | 0x341F8000, 32 KiB | stack |
| AXISRAM1 | 0x34080000, 512 KiB | data, bss, heap |
| AXISRAM3..6 | 0x34200000, 1792 KiB | NPU activations (`HAL_NPU_RAM_SECTION` when no network is linked) |
| PSRAM | 0x90000000, 16 MiB | frame buffers (`HAL_EXT_RAM_SECTION`), then encoder buffers (`HAL_EXT_NOCACHE_SECTION`, not cached) |
| PSRAM | 0x91000000, 16 MiB | network buffers |
| NOR flash | 0x70200000 | network blobs placed by the linker (`.norx`, written to `<app>_nor.hex`) |
| NOR flash | 0x70380000 | network weights |

If the firmware puts buffers in a RAM that failed to come up, it stops there with a message.

### Run in SITL

First get the model and the test images:

```bash
python Tools/scripts/get_assets.py
```

Then run each of these in its own terminal:

```bash
python Tools/vision/nn_server.py          # "NPU": runs the .tflite model
python Tools/vision/display_viewer.py     # "LCD": shows the annotated framebuffer
build/sitl/bin/persondetect               # the firmware
python Tools/vision/udp_sender.py --source test_images --size 256x256 --fps 5   # "camera"
```

`nn_server.py` returns the raw output tensors. Decoding and NMS run in the firmware's
C++ (`NP_ObjectDetect`), so the PC tests the same code that runs on the board. To run without
a model, use `persondetect --camera=testpattern --npu=stub`. Use `persondetect --help` to list all options.

### ObjectFollow in SITL

ObjectFollow needs no model to try: the stub NPU reports the brightest area of the
frame, which in the test pattern is the moving white square.

```bash
build/sitl/bin/objectfollow --camera=testpattern --npu=stub --display=udp --mavlink-to=127.0.0.1:14550
python Tools/vision/display_viewer.py     # target in red, other tracks in green
```

It guides the vehicle only while the autopilot's heartbeat is fresh, the vehicle is armed and
it is in a mode that accepts guidance (`MAV_MODE_FLAG_GUIDED_ENABLED`, e.g. GUIDED / OFFBOARD).
Then it sends `SET_POSITION_TARGET_LOCAL_NED` in the body frame (forward speed and yaw rate)
every 50 ms; when the target is lost the command ramps to zero (hover). Arming and the
mode stay with the pilot. Point it at a SITL autopilot or MAVProxy with `--mavlink-to`; it also
sends `CAMERA_TRACKING_IMAGE_STATUS` and `NAMED_VALUE_FLOAT` `FOL_ID`, `FOL_VX`, `FOL_YAWR`.
Options: `--class=N` (follow only this class), `--target-height=0..1` (wanted box height,
sets the distance). Gains and limits are in `NP_FollowController::Params`.

### VideoStream in SITL

```bash
build/sitl/bin/videostream --camera=testpattern --stream-to=127.0.0.1:5600
python Tools/vision/rtp_viewer.py --port 5600
```

It prints an SDP description; save it as `stream.sdp` to play the stream with
`ffplay -protocol_whitelist file,udp,rtp stream.sdp` or VLC. Options: `--codec=jpeg|h264`,
`--quality=1..100` (JPEG), `--bitrate=KBIT_S` and `--gop=N` (H.264), `--fps=N`, `--max-frames=N`,
`--record=/video.h264` (also write the stream to the SD card: raw H.264, or JPEG frames for `.mjpeg`). In SITL the JPEG encoder runs in software;
on the board the JPEG codec does it.

H.264 in SITL uses minih264, a software encoder (Baseline profile, IDR every 30 frames,
SPS/PPS before each IDR, like the board's VENC output):

```bash
python Tools/scripts/get_minih264.py      # minih264 encoder (CC0), into modules/minih264
./waf configure --board sitl --enable-swh264
./waf videostream
build/sitl/bin/videostream --camera=testpattern --codec=h264 --stream-to=127.0.0.1:5600
python Tools/vision/rtp_viewer.py --port 5600 --save-h264 out/stream.h264
```

`rtp_viewer.py` takes the H.264 stream apart itself (single NAL units, STAP-A, FU-A),
reports lost packets and NAL unit counts, and decodes it live when PyAV is installed
(`pip install av`); otherwise it decodes the saved `.h264` file with OpenCV when it stops.
On the board the VENC encodes:

```bash
python Tools/scripts/get_venc.py          # VeriSilicon H1 encoder library from STM32CubeN6 (BSD-3)
./waf configure --board N6570-DK --enable-venc
./waf videostream
```

Without a board, `python Tools/tests/venc_host/run.py` runs the VENC driver and the encoder
library on the PC against a model of the VENC registers. It checks the configuration the
library accepts, the SPS/PPS, the buffer addresses given to the hardware, IDR spacing,
status handling and the time-out. The pictures themselves need the board.

### SD card

Applications use files through `NP_Filesystem` (open / read / write / seek, folders,
`write_file()` that replaces a file all at once, free space). On the board it is FatFs on
the microSD card: SDMMC2, 4-bit bus at 25 MHz, the internal DMA, FAT12/16/32 and exFAT.
In SITL the "card" is a folder, `./sdcard` or `--sd-dir=PATH`, or a disk image that goes
through the same FatFs code as the board:

```bash
build/sitl/bin/sdtest                                   # folder ./sdcard
build/sitl/bin/sdtest --sd-image=sd.img                 # new 64 MiB image, formatted
build/sitl/bin/sdtest --sd-image=sd.img --sd-image-mb=300 --sd-format=exfat
```

`sdtest` (`Tools/tests/sdcard`) writes, reads back and removes files in `/n6test` and prints
`SDTEST PASS`; `./waf sdtest --upload` runs it on the board. N6Pilot never formats a card on
its own (except a new SITL image); `NP_Filesystem::format()` does it when asked.

### Links

| Link | SITL | Board |
|---|---|---|
| Console | stdout | USART1, ST-LINK virtual COM port, 115200 |
| SERIAL1 (MAVLink by default) | TCP 5762 | USART2, Arduino D0/D1, GPDMA |
| UDP (MAVLink, video, frames) | host sockets | ETH1 RGMII + RTL8211F PHY, lwIP, DHCP (static fallback in `board_config.h`) |
| CAN (DroneCAN) | UDP multicast bus, `--can-bus=N` | FDCAN1, 1 Mbit/s (a CAN transceiver is needed) |
| SD card | folder (`--sd-dir`) or image (`--sd-image`) | microSD slot, SDMMC2, 4-bit, internal DMA |

Serial ports take a protocol and a baud rate: `--define NP_SERIAL1_PROTOCOL=NP_SERIALMANAGER_PROTOCOL_MAVLINK`
and `--define NP_SERIAL1_BAUD=921600` at configure time, or `--serial1-protocol=mavlink` and
`--serial1-baud=N` in SITL.

## The pipeline, and how it uses the hardware

```
camera ──(DCMIPP pipe 2: scale + RGB888)──► NPU input (NPU SRAM, cache-aligned)
   │                                             │ npu.start()  (async)
   └─(pipe 1)─► frame ─(DMA2D blit)─► LCD framebuffer (PSRAM)      ← overlaps inference
                                                 │ npu.wait()
                      NP_ObjectDetect: int8 threshold → decode → NMS
                                                 │
                     boxes on LCD · MAVLink · DroneCAN · UDP reply
```

| Block | Used for | Driver |
|---|---|---|
| Neural-ART NPU | inference, asynchronous, interrupt on completion | `NP_HAL_N6/npu_hw.cpp`, `NP_NPU` |
| DCMIPP + CSI-2 | IMX335 RAW10 → ISP → pipe 1 (display, RGB565, triple buffered) and pipe 2 (NN input, RGB888) | `camera.cpp` |
| DMA2D | frame → framebuffer blits, pixel-format conversion, fills | `GFX2D_DMA2D.cpp` |
| LTDC | 800x480 RGB565 LCD, double buffered | `lcd.cpp` |
| JPEG codec | baseline JPEG, GPDMA in and out | `jpeg_hw.cpp`, `NP_JPEG` |
| VENC | H.264 through the VeriSilicon H1 library | `venc.cpp`, `NP_VideoEncoder` |
| GPDMA | JPEG FIFOs, USART2 TX/RX | `dma.cpp` |
| ETH1 | Ethernet with its own DMA | `eth.cpp`, `Network.cpp` |
| SDMMC2 | microSD card, internal DMA, interrupt on completion | `sdcard.cpp`, `NP_Filesystem` |

## Models: train → test → deploy

```bash
python Tools/model/n6_model.py fetch                    # ST Model Zoo person detector
python Tools/model/n6_model.py test test_images         # Python reference, annotated images
python Tools/model/n6_model.py train --services ../stm32ai-modelzoo-services \
       --config Tools/model/configs/person_yolox_finetune.yaml
python Tools/model/n6_model.py convert models/my_model.tflite   # ST Edge AI Core -> NPU code
```

- Training uses [ST Model Zoo services](https://github.com/STMicroelectronics/stm32ai-modelzoo-services).
- Conversion needs the `stedgeai` command line tool (ST Edge AI Core). It uses the memory map in
  `Tools/model/mpools` and writes the network C code plus `network_weights.hex` to `build/models/<name>`.
- Build for the NPU, then program the weights into the NOR flash once (ST-LINK, STM32CubeProgrammer):

```bash
./waf configure --board N6570-DK --enable-npu-neuralart --npu-model=build/models/<name>
./waf persondetect
python Tools/scripts/uploader_n6.py --flash-weights build/models/<name>/network_weights.hex
```

The Neural-ART runtime (`ll_aton`) is not part of this repository. waf takes it from your
ST Edge AI install: `$STEDGEAI_CORE_DIR/Middlewares/ST/AI`, or `--npu-runtime=<dir>`.
- A model with a new output layout also needs a decoder in `NP_ObjectDetect`.

## Flight controller integration

- **MAVLink**: the board sends a HEARTBEAT as an onboard controller (compid 191, sysid 1 by default),
  `CAMERA_TRACKING_IMAGE_STATUS` with the best detection, and `NAMED_VALUE_INT DET_CNT`.
  In SITL it sends to `--mavlink-to=ip:port` (default 127.0.0.1:14550). The headers are generated
  at configure time from `modules/mavlink` (common dialect) with `modules/pymavlink`.
- **DroneCAN** (`--enable-dronecan`): the board broadcasts NodeStatus, answers GetNodeInfo
  as `org.n6pilot.<app>`, and sends `debug.KeyValue` messages, over FDCAN1 on the board
  and a UDP multicast bus in SITL.

## Status

Nothing below has run on a board yet: the board column says what is written and builds.
When a board arrives, each driver is to be brought up one by one.

| Area | SITL | STM32N6570-DK |
|---|---|---|
| Build, startup, caches, MPU, timing | done | written |
| Threads, semaphores | host threads | FreeRTOS 11, Cortex-M55 port, static memory |
| Clocks (PLL1, CPU 600 MHz, 800 MHz option) | – | written |
| NPU RAM, PSRAM (XSPI1), NOR flash (XSPI2) | – | written, memory-mapped |
| Console, serial ports | stdout, TCP | USART1; USART2 with GPDMA |
| Camera | UDP, test pattern | IMX335 over CSI-2 + DCMIPP, auto exposure; test pattern |
| NPU | real model via nn_server.py, stub | Neural-ART, async + interrupt; stub |
| Display | UDP viewer | LTDC + DMA2D |
| JPEG | software encoder | JPEG codec + GPDMA |
| H.264 | software encoder, minih264 (`--enable-swh264`) | VENC (`--enable-venc`) |
| Ethernet | host sockets | ETH1 RGMII + lwIP |
| SD card, files | folder or FAT / exFAT image (FatFs) | SDMMC2 + IDMA, FatFs |
| MAVLink | UDP, TCP serial | USART2, UDP |
| DroneCAN | UDP multicast bus | FDCAN1 |
| Tracking, following | done | builds |
| Upload | – | ROM bootloader over UART; NOR images over ST-LINK (`uploader_n6.py`) |

## License

N6Pilot is GPLv3 (see `COPYING.txt`). Submodules keep their own licenses. The
ST Neural-ART runtime and code generated by ST Edge AI Core come under ST's license
(SLA0044), so they are not in this repository and are taken from your own ST install at
build time. Check that license's compatibility with GPLv3 before you distribute binaries
that link them.

The H.264 encoder library (VeriSilicon, distributed in STM32CubeN6) is dual-licensed
GPL-2.0 / BSD-3-Clause; N6Pilot uses it under BSD-3-Clause and fetches it with
`Tools/scripts/get_venc.py`. The SITL H.264 encoder, minih264, is public domain (CC0 1.0)
and is fetched with `Tools/scripts/get_minih264.py`. FatFs (`libraries/NP_Filesystem/fatfs`,
by ChaN) is under its own BSD-style license, which is compatible with the GPL. The IMX335 register table in `NP_HAL_N6/imx335_regs.h` comes from
ST's BSD-3-Clause camera component and keeps its notice.
