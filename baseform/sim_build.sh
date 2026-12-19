#!/usr/bin/env bash
# Headless movement-simulation benchmark build.
#
#   ./sim_build.sh native A  [out]     # -O2
#   ./sim_build.sh native B  [out]     # -O2 -ffp-contract=off -fno-fast-math
#   ./sim_build.sh wasm   B  [out.js]  # emscripten, node environment
#
# EXTRA_CFLAGS adds flags to both native and wasm builds, e.g. EXTRA_CFLAGS=-march=native.
# Run inside the project devshell: nix develop ..#baseform -c ./sim_build.sh native B
set -e
cd "$(dirname "$0")"
KIND=${1:-native}
VAR=${2:-A}
if [ "$KIND" = wasm ]; then
  OUT=${3:-sim_build/sim_bench_wasm_$VAR.js}
else
  OUT=${3:-sim_build/sim_bench_native_$VAR}
fi
SRC="src/sim_bench.c src/update.c src/celery.c src/collision.c src/generate.c src/init.c src/coremath/sinf.c src/coremath/cosf.c src/coremath/tanf.c src/coremath/atanf.c src/coremath/powf.c src/coremath/expf.c"
RL=${RAYLIB_SRC:-raylib/src}
CFLAGS="-std=gnu2x -Wall -Wextra -Wno-unused-parameter"
case "$VAR" in
  A) CFLAGS="$CFLAGS -O2" ;;
  B) CFLAGS="$CFLAGS -O2 -ffp-contract=off -fno-fast-math" ;;
  *) echo "variant must be A or B" >&2; exit 2 ;;
esac
if [ -n "$EXTRA_CFLAGS" ]; then CFLAGS="$CFLAGS $EXTRA_CFLAGS"; fi
mkdir -p "$(dirname "$OUT")"
if [ "$KIND" = wasm ]; then
  emcc $SRC $CFLAGS -I"$RL" -o "$OUT" \
    -DFE_INVALID=0 -DFE_INEXACT=0 -sENVIRONMENT=node -sFILESYSTEM=0 -sSINGLE_FILE=1 -sINITIAL_MEMORY=128MB \
    -sALLOW_MEMORY_GROWTH=0 -sSTACK_SIZE=1MB -sEXIT_RUNTIME=1
else
  ${CC:-cc} $SRC $CFLAGS -I"$RL" -Isrc/sim_shim -lm -o "$OUT"
fi
echo "built $OUT"
