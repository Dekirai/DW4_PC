#pragma once

// The MSL math library as CodeWarrior compiled it into the DOL (fdlibm 5.3,
// multiply-adds fused): the double results the original's math routines
// return, bit for bit, for code that must follow the original's rounding
// (the engine reaches them through dw4::engine::gekko and dw4::sim).
//   sin 800A2AE4, cos 800A257C, tan 800A2BBC (__kernel_tan 800A1FE4),
//   asin 800A2C54 (__ieee754_asin 8009F678), acos 800A2C34
//   (__ieee754_acos 8009F43C), atan 800A21F8, atan2 800A2C74
//   (__ieee754_atan2 8009F8B0), exp 800A2C94 (__ieee754_exp 8009FB40),
//   log 800A2CD4 (__ieee754_log 800A00A0), log10 800A2CF4
//   (__ieee754_log10 800A031C), pow 800A2D14 (__ieee754_pow 800A042C).
// The argument reduction (__ieee754_rem_pio2 800A0C5C) is followed up to
// |x| <= 2^20 pi / 2 (ix <= 0x413921fb); the table reduction beyond
// (__kernel_rem_pio2 800A10F0, never reached by the game's angles) is
// replaced by an exact IEEE remainder (the same result on every platform,
// not the original's).
// Square roots (__ieee754_sqrt 800A2D34) are correctly rounded, as
// std::sqrt is. Special results: the original's NaN for an invalid
// argument (log of a negative number, pow of a negative number to a
// fraction, ...) is std::numeric_limits<double>::quiet_NaN(), the Gekko's
// default NaN; a NaN argument comes back as the routine passes it on.
// tools/msl_golden.py runs the DOL's own instructions for the golden
// vectors (tests/msl_math_tests.cpp).
namespace dw4::msl {

double sin(double x);
double cos(double x);
double tan(double x);
double asin(double x);
double acos(double x);
double atan(double x);
double atan2(double y, double x);
double exp(double x);
double log(double x);
double log10(double x);
double pow(double x, double y);

} // namespace dw4::msl
