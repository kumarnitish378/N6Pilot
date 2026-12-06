# N6Pilot

[![build](https://github.com/kumarnitish378/N6Pilot/actions/workflows/build.yml/badge.svg)](https://github.com/kumarnitish378/N6Pilot/actions/workflows/build.yml)

Open-source firmware framework for **STM32N6** vision applications (Cortex-M55 +
Neural-ART NPU). Write an application once, run it on your PC (SITL), then build
it for the board.

- **C++17, no vendor HAL**: hardware is reached through `NP_HAL` and CMSIS headers only
- **waf build**: `./waf configure --board ...`, `./waf persondetect`, `--enable-*/--disable-*`
- **Ubuntu and Windows**, with the same commands on both
- **Accelerator first**: zero-copy camera → NPU input in NPU SRAM, asynchronous inference,
  2D-accelerator (DMA2D) blits overlapping the NPU, int8-domain thresholding in the decoders
- **FreeRTOS** on the board, host threads in SITL, behind one thread API
- **MAVLink** and **DroneCAN**, so a board can sit next to a flight controller as a smart camera
- **GPLv3**

> Status: the SITL build runs the full pipeline with a real ST Model Zoo person
> detector. The STM32N6570-DK build compiles and links, also with a real network
> on the Neural-ART NPU. Clocks, NPU RAM, PSRAM, NOR flash, the NPU and the UART
> console are written but not yet tested on a board; the camera, LCD, Ethernet and
> CAN drivers are not written yet. See [Status](#status).

## Layout

```
N6Pilot/
├── PersonDetect/            application: PersonDetect.cpp, config.h, wscript
├── libraries/
│   ├── NP_HAL/              hardware abstraction: Console, Scheduler, Util, Network, CANIface, GFX2D
│   ├── NP_HAL_SITL/         HAL for the PC (Windows / Linux)
│   ├── NP_HAL_N6/           HAL for STM32N6: startup, linker scripts, hwdef/<board>/hwdef.dat
│   ├── NP_Camera/           frontend + backends: UDP, TestPattern, DCMIPP
│   ├── NP_NPU/              frontend + backends: SITL (nn_server.py), Stub, NeuralART
│   ├── NP_ObjectDetect/     model table, YOLOX / stub decoders, NMS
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
│   └── scripts/             get_assets.py, uploader_n6.py
├── modules/                 git submodules: waf, CMSIS_6, cmsis-device-n6, FreeRTOS-Kernel, mavlink, pymavlink, DroneCAN/*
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
- Large buffers go into memory regions by attribute: `HAL_NPU_RAM_SECTION` (NPU SRAM) and
  `HAL_EXT_RAM_SECTION` (PSRAM). Buffers are aligned to `HAL_CACHE_LINE_SIZE`.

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
./waf persondetect                    # -> build/sitl/bin/persondetect

./waf configure --board N6570-DK
./waf persondetect                    # -> build/N6570-DK/bin/persondetect.elf / .bin
./waf persondetect --upload --upload-port COM5     # ROM bootloader over UART
```

Configure options:

| Option | Effect |
|---|---|
| `--debug` | `-O0 -g` |
| `--define NAME=VALUE` | extra define, e.g. `--define NP_NPU_SITL_PORT=5102` |
| `--enable-X` / `--disable-X` | features: `camera-udp`, `camera-testpattern`, `camera-dcmipp`, `display-udp`, `display-ltdc`, `npu-sitl`, `npu-stub`, `npu-neuralart`, `mavlink`, `dronecan` (`./waf --help`) |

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
| PSRAM | 0x90000000, 16 MiB | frame buffers (`HAL_EXT_RAM_SECTION`) |
| PSRAM | 0x91000000, 16 MiB | network buffers |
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
  as `org.n6pilot.persondetect`, and sends `debug.KeyValue` messages. It needs a CAN driver
  (STM32N6 FDCAN, TODO).

## Status

| Area | SITL | STM32N6570-DK |
|---|---|---|
| Build system, startup, caches, timing | done | done (compiles; boot untested) |
| Threads, semaphores | host threads | FreeRTOS 11 (Cortex-M55 port, static memory; untested) |
| Clocks (PLL1, CPU 600 MHz, 800 MHz option) | – | written, untested |
| NPU RAM (AXISRAM3..6) power-up | – | written, untested |
| PSRAM (XSPI1, memory-mapped, self-test) | – | written, untested |
| NOR flash (XSPI2, octal DTR, memory-mapped) | – | written, untested |
| Console | stdout | USART1 on the ST-LINK COM port, 115200 (written, untested) |
| Camera | UDP, test pattern | test pattern; DCMIPP TODO |
| NPU | real model via nn_server.py | Neural-ART backend, async; the waiting thread sleeps until the NPU interrupt (untested) |
| Display | UDP viewer | LTDC TODO; DMA2D TODO (software blit now) |
| MAVLink | UDP | UART TODO |
| DroneCAN | compiles | FDCAN TODO |
| Upload | – | ROM bootloader over UART; weights over ST-LINK (`uploader_n6.py`, unverified) |

## License

N6Pilot is GPLv3 (see `COPYING.txt`). Submodules keep their own licenses. The
ST Neural-ART runtime and code generated by ST Edge AI Core come under ST's license
(SLA0044), so they are not in this repository and are taken from your own ST install at
build time. Check that license's compatibility with GPLv3 before you distribute binaries
that link them.
