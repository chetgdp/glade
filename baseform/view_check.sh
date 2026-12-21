#!/bin/bash
# Native per-frame check of the first-person knife view model: joint limits, knife-hand penetration,
# knife attached until the throw's release. Builds src/view_check.c and runs it; exit 0 = every frame passes.
#   ./view_check.sh            # the check
#   ./view_check.sh dump <clip> <s> out.obj   # one posed frame as an OBJ
set -e
cd "$(dirname "$0")"
RL="${RAYLIB_SRC:-raylib/src}"
mkdir -p sim_build
cc src/view_check.c src/kunai.c src/update.c src/celery.c src/collision.c src/generate.c src/init.c \
  src/coremath/sinf.c src/coremath/cosf.c src/coremath/tanf.c src/coremath/atanf.c src/coremath/powf.c src/coremath/expf.c \
  -std=gnu2x -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-missing-field-initializers \
  -Isrc -I"$RL" -Isrc/sim_shim --embed-dir=src/shaders -lm -o sim_build/view_check
exec sim_build/view_check "$@"
