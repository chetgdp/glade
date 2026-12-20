#!/bin/bash
# Build raylib 6.2 (PLATFORM_WEB, WebGL2 / GLSL ES 3.00) + src/*.c into one SINGLE_FILE
# emscripten JS, then pack with histos. Shaders are compiled in with #embed.
set -e
if ! command -v histos >/dev/null 2>&1 && [ -f "$HOME/.cargo/env" ]; then
  source "$HOME/.cargo/env"
fi
cd "$(dirname "$0")"
mkdir -p obj
RL="${RAYLIB_SRC:-raylib/src}"
CFG="-DPLATFORM_WEB -DGRAPHICS_API_OPENGL_ES3 \
 -DSUPPORT_MODULE_RAUDIO=0 -DSUPPORT_TRACELOG=0 -DSUPPORT_FILEFORMAT_FNT=0 -DSUPPORT_FILEFORMAT_BDF=0 \
 -DSUPPORT_SCREEN_CAPTURE=0 -DSUPPORT_COMPRESSION_API=0 -DSUPPORT_AUTOMATION_EVENTS=0 -DSUPPORT_GESTURES_SYSTEM=0 -DSUPPORT_CAMERA_SYSTEM=0 \
 -DSUPPORT_FILEFORMAT_PNG=0 -DSUPPORT_FILEFORMAT_BMP=0 -DSUPPORT_FILEFORMAT_GIF=0 -DSUPPORT_FILEFORMAT_QOI=0 -DSUPPORT_FILEFORMAT_DDS=0 \
 -DSUPPORT_FILEFORMAT_OBJ=0 -DSUPPORT_FILEFORMAT_MTL=0 -DSUPPORT_FILEFORMAT_IQM=0 -DSUPPORT_FILEFORMAT_GLTF=0 -DSUPPORT_FILEFORMAT_VOX=0 -DSUPPORT_FILEFORMAT_M3D=0"
mkdir -p obj
for m in rcore rshapes rtextures rtext rmodels; do
  emcc -c $RL/$m.c -o obj/$m.o -Oz -flto -std=gnu99 $CFG -I$RL -I$RL/external/glfw/include -w
done
# Strict float so the sim gives the same bits as the native test build (FMA fusing broke that by tick 81).
emcc src/main.c src/init.c src/update.c src/celery.c src/player_rig.c src/kunai.c src/knife.c src/collision.c src/generate.c src/bvh.c src/noise.c src/draw.c src/vgi.c src/light.c src/ris.c src/sky.c src/perf.c src/coremath/sinf.c src/coremath/cosf.c src/coremath/tanf.c src/coremath/atanf.c src/coremath/powf.c src/coremath/expf.c obj/*.o -o scene.wasm.js -I$RL -Oz -flto -std=gnu2x -ffp-contract=off -fno-fast-math --embed-dir=src/shaders $CFG \
  -DFE_INVALID=0 -DFE_INEXACT=0 -sUSE_GLFW=3 -sSINGLE_FILE=1 -sENVIRONMENT=web -sFILESYSTEM=0 -sMALLOC=emmalloc \
  -sMODULARIZE=1 -sEXPORT_NAME=RaylibApp -sEXPORTED_FUNCTIONS=_main \
  -sINITIAL_MEMORY=96MB -sALLOW_MEMORY_GROWTH=0 -sSTACK_SIZE=256KB -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
  --closure 1
ls -l scene.wasm.js
histos histos.yaml -o baseform.html
ls -l baseform.html
