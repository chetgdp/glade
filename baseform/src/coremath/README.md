# CORE-MATH binary32 functions

Vendored unmodified from the CORE-MATH project, commit
`e47f6991d5504025b5f533109c4bf0d82a02e905` (2026-12-13),
<https://gitlab.inria.fr/core-math/core-math.git> — MIT licence, see `LICENSE`.

Files: `sinf.c` (cr_sinf), `cosf.c` (cr_cosf), `tanf.c` (cr_tanf),
`atanf.c` (cr_atanf), `powf.c` (cr_powf), `expf.c` (cr_expf). Only the functions
called by the simulation sources are vendored; declarations live in `cm_math.h`.

The sim keeps the system libm for operations that are exact or hardware-correctly-
rounded on every target: `sqrtf`, `fabsf`, `floorf`, `ceilf`, `fminf`, `fmaxf`.
The one double-precision `pow` in `update.c` (`source_mouse_scale`) stays on the
system libm; it is not on the simulation path (only the customaccel 1/2 branch).

`tanf.c` raises `FE_INVALID` and `powf.c` saves/restores `FE_INEXACT`; emscripten's
`fenv.h` lacks those macros, so the wasm build compiles with `-DFE_INVALID=0
-DFE_INEXACT=0`. It only disables FP status flags (which wasm does not implement);
the returned bits are unaffected.
