#pragma once

// The start-up self-test of the simulation's math (docs/ANDROID.md,
// "Determinism across platforms"; src/engine/sim_selftest.cpp): golden
// vectors of the MSL routines (results of the DOL's own instructions,
// tools/msl_golden.py), of the Gekko arithmetic the engine models (fused
// multiply-adds rounded once, the single-precision operations, frsqrte and
// its Newton steps), of dw4::sim's conversion and NaN rules, and one
// expression a compiler contracts into a fused multiply-add if it may (the
// simulation's targets are built without contraction, CMakeLists.txt). It
// replaces the online CPU gate's FMA3 condition (docs/SEAMLESS.md 6.12: the
// host libm is no longer on the simulation path).
namespace dw4::engine {

// Empty (nullptr) when every check passes, else the first failure's name.
// Computed once; later calls return the same.
const char* sim_self_test_failure();

// The contraction-sensitive expression: a * b + c with a = 1 + 2^-27,
// b = 1 - 2^-27 and c = -1 read through volatile objects. Rounded first
// (no contraction) it is 0; fused it is -2^-54.
double sim_contraction_probe();

} // namespace dw4::engine
