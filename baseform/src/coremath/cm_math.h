// cm_math.h
// Correctly-rounded binary32 libm replacements for the simulation sources.
// CORE-MATH guarantees the same bits for a given input on every IEEE-754 target,
// which is what makes the headless sim reproducible across arm64, x86_64 and wasm.
// Build with -ffp-contract=off -fno-fast-math: CORE-MATH's rounding proofs assume
// exact double intermediates and no contraction.
#ifndef CM_MATH_H
#define CM_MATH_H

float cr_sinf(float x);
float cr_cosf(float x);
float cr_tanf(float x);
float cr_atanf(float x);
float cr_powf(float x, float y);
float cr_expf(float x);

#endif
