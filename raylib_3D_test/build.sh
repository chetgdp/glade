#!/bin/bash
# Build raylib 6.2 (PLATFORM_WEB, WebGL1) + scene.c into one SINGLE_FILE emscripten JS, then pack with histos.
set -e
if ! command -v emcc >/dev/null 2>&1 && [ -f /workspace/histos-c-wasm/emsdk/emsdk_env.sh ]; then
  source /workspace/histos-c-wasm/emsdk/emsdk_env.sh >/dev/null 2>&1
fi
if ! command -v histos >/dev/null 2>&1 && [ -f "$HOME/.cargo/env" ]; then
  source "$HOME/.cargo/env"
fi
cd "$(dirname "$0")"
mkdir -p obj
cp -n ../histos-raylib-3d/obj/*.o obj/ 2>/dev/null || true
RL="${RAYLIB_SRC:-raylib/src}"
CFG="-DPLATFORM_WEB -DGRAPHICS_API_OPENGL_ES2 \
 -DSUPPORT_MODULE_RAUDIO=0 -DSUPPORT_MODULE_RTEXT=0 -DSUPPORT_TRACELOG=0 \
 -DSUPPORT_SCREEN_CAPTURE=0 -DSUPPORT_COMPRESSION_API=0 -DSUPPORT_AUTOMATION_EVENTS=0 -DSUPPORT_GESTURES_SYSTEM=0 -DSUPPORT_CAMERA_SYSTEM=0 \
 -DSUPPORT_FILEFORMAT_PNG=0 -DSUPPORT_FILEFORMAT_BMP=0 -DSUPPORT_FILEFORMAT_GIF=0 -DSUPPORT_FILEFORMAT_QOI=0 -DSUPPORT_FILEFORMAT_DDS=0 \
 -DSUPPORT_FILEFORMAT_OBJ=0 -DSUPPORT_FILEFORMAT_MTL=0 -DSUPPORT_FILEFORMAT_IQM=0 -DSUPPORT_FILEFORMAT_GLTF=0 -DSUPPORT_FILEFORMAT_VOX=0 -DSUPPORT_FILEFORMAT_M3D=0"
mkdir -p obj
for m in rcore rshapes rtextures rmodels; do
  emcc -c $RL/$m.c -o obj/$m.o -Oz -flto -std=gnu99 $CFG -I$RL -I$RL/external/glfw/include -w
done
emcc src/scene.c obj/*.o -o scene.wasm.js -I$RL -Oz -flto $CFG \
  -sUSE_GLFW=3 -sSINGLE_FILE=1 -sENVIRONMENT=web -sFILESYSTEM=0 -sMALLOC=emmalloc \
  -sMODULARIZE=1 -sEXPORT_NAME=RaylibApp -sEXPORTED_FUNCTIONS=_main,_rl_frames,_rl_locked,_rl_pitch,_rl_yaw,_rl_x,_rl_y,_rl_z,_rl_fovx,_rl_fovy,_rl_aspect,_rl_feet_y,_rl_hspeed,_rl_vy,_rl_stamina,_rl_state \
  -sINITIAL_MEMORY=16MB -sALLOW_MEMORY_GROWTH=0 -sSTACK_SIZE=256KB -sMIN_WEBGL_VERSION=1 -sMAX_WEBGL_VERSION=1 \
  --closure 1
ls -l scene.wasm.js
histos histos.yaml -o index.html
ls -l index.html
