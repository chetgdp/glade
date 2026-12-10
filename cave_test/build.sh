#!/bin/bash
# Build raylib 6.2 (PLATFORM_WEB, WebGL2 / GLSL ES 3.00) + src/*.c into one SINGLE_FILE
# emscripten JS, then pack with histos. The article, fonts and shaders are compiled in with #embed;
# text.c takes stb_truetype from raylib's external/ (-I$RL).
set -e
cd "$(dirname "$0")"
RL="${RAYLIB_SRC:?run inside nix develop .#cave_test}"
: "${CAVE_TITLE_FONT:?run inside nix develop .#cave_test}" "${CAVE_BODY_FONT:?run inside nix develop .#cave_test}"
mkdir -p obj
cp -f "$CAVE_TITLE_FONT" obj/title.ttf
cp -f "$CAVE_BODY_FONT" obj/body.ttf
CFG="-DPLATFORM_WEB -DGRAPHICS_API_OPENGL_ES3 \
 -DSUPPORT_MODULE_RAUDIO=0 -DSUPPORT_TRACELOG=0 \
 -DSUPPORT_SCREEN_CAPTURE=0 -DSUPPORT_COMPRESSION_API=0 -DSUPPORT_AUTOMATION_EVENTS=0 -DSUPPORT_GESTURES_SYSTEM=0 -DSUPPORT_CAMERA_SYSTEM=0 \
 -DSUPPORT_FILEFORMAT_PNG=0 -DSUPPORT_FILEFORMAT_BMP=0 -DSUPPORT_FILEFORMAT_GIF=0 -DSUPPORT_FILEFORMAT_QOI=0 -DSUPPORT_FILEFORMAT_DDS=0 \
 -DSUPPORT_FILEFORMAT_FNT=0 -DSUPPORT_FILEFORMAT_BDF=0 \
 -DSUPPORT_FILEFORMAT_OBJ=0 -DSUPPORT_FILEFORMAT_MTL=0 -DSUPPORT_FILEFORMAT_IQM=0 -DSUPPORT_FILEFORMAT_GLTF=0 -DSUPPORT_FILEFORMAT_VOX=0 -DSUPPORT_FILEFORMAT_M3D=0"
# raylib objects are cached per config: delete obj/ after changing CFG.
for m in rcore rshapes rtextures rtext rmodels; do
  [ -f obj/$m.o ] || emcc -c $RL/$m.c -o obj/$m.o -Oz -flto -std=gnu99 $CFG -I$RL -I$RL/external/glfw/include -w
done
emcc src/main.c src/init.c src/update.c src/draw.c src/cave.c src/text.c src/bvh.c src/noise.c src/vgi.c src/light.c \
  src/ris.c src/perf.c src/move.c src/collision.c src/shell.c src/exit.c src/ladder.c src/chauvet_plan.c obj/rcore.o obj/rshapes.o obj/rtextures.o obj/rtext.o obj/rmodels.o \
  -o scene.wasm.js -I$RL -Isrc -Oz -flto -std=gnu2x --embed-dir=obj --embed-dir=src/shaders --embed-dir=. $CFG \
  -sUSE_GLFW=3 -sSINGLE_FILE=1 -sENVIRONMENT=web -sFILESYSTEM=0 -sMALLOC=emmalloc \
  -sMODULARIZE=1 -sEXPORT_NAME=RaylibApp -sEXPORTED_FUNCTIONS=_main \
  -sINITIAL_MEMORY=128MB -sALLOW_MEMORY_GROWTH=0 -sSTACK_SIZE=256KB -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
  --closure 1
ls -l scene.wasm.js
histos histos.yaml -o cave_test.html
ls -l cave_test.html
