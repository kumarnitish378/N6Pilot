# PC (host) build of the STM32N6 vision app.
# The board build lives in board/ (STM32CubeIDE project) and reuses src/ and config/.
#
#   cmake -S . -B build -G Ninja            (or -G "MinGW Makefiles")
#   cmake --build build
#   cmake -S . -B build -DDISPLAY_SINK=NONE   # change a switch
cmake_minimum_required(VERSION 3.20)
project(n6_vision_host C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Macro switches (host only supports the PC-capable options)
set(FRAME_SOURCE "UDP"  CACHE STRING "Frame source: UDP")
set(DISPLAY_SINK "UDP"  CACHE STRING "Display sink: UDP or NONE")
set(NN_BACKEND   "HOST_REF" CACHE STRING "NN backend: HOST_REF (real model via tools/nn_server.py) or STUB")
set(APP_MAX_FRAMES 0    CACHE STRING "Stop after N frames (0 = forever)")
set_property(CACHE FRAME_SOURCE PROPERTY STRINGS UDP)
set_property(CACHE DISPLAY_SINK PROPERTY STRINGS UDP NONE)
set_property(CACHE NN_BACKEND   PROPERTY STRINGS HOST_REF STUB)

add_executable(n6_app_host
    src/app/main.c
    src/app/pipeline.c
    src/app/postprocess.c
    src/app/gfx.c
    src/common/udp_chunk.c
    src/frame_source/frame_source_udp.c
    src/frame_source/frame_source_camera.c
    src/display/display_udp.c
    src/display/display_none.c
    src/display/display_lcd.c
    src/nn/nn_stub.c
    src/nn/nn_host_ref.c
    src/nn/nn_npu.c
    src/platform/host/platform_host.c
    src/platform/host/net_udp_host.c
)

target_include_directories(n6_app_host PRIVATE
    config
    src/app
    src/common
    src/platform
    src/frame_source
    src/display
    src/nn
)

target_compile_definitions(n6_app_host PRIVATE
    APP_HOST_BUILD
    FRAME_SOURCE=FRAME_SRC_${FRAME_SOURCE}
    DISPLAY_SINK=DISPLAY_${DISPLAY_SINK}
    NN_BACKEND=NN_BACKEND_${NN_BACKEND}
    APP_MAX_FRAMES=${APP_MAX_FRAMES}
)

if(WIN32)
    target_compile_definitions(n6_app_host PRIVATE _WIN32_WINNT=0x0601 _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(n6_app_host PRIVATE ws2_32)
endif()

if(MSVC)
    # C4206: board-only files are intentionally empty in the PC build
    target_compile_options(n6_app_host PRIVATE /W4 /wd4206)
else()
    target_compile_options(n6_app_host PRIVATE -Wall -Wextra -O2)
    target_link_libraries(n6_app_host PRIVATE m)
endif()
