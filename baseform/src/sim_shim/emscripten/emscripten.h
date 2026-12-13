// sim_shim/emscripten/emscripten.h
// Native build shim for the headless movement benchmark (sim_bench.c).
// The gameplay sources are compiled unchanged, but the benchmark never calls the input
// sampling code that reaches the browser, so the EM_ASM forms only need to compile.
#ifndef SIM_SHIM_EMSCRIPTEN_H
#define SIM_SHIM_EMSCRIPTEN_H

#define EM_ASM(...) ((void)0)
#define EM_ASM_INT(...) 0
#define EM_ASM_DOUBLE(...) 0.0

#endif
