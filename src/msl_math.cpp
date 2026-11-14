#include "dw4/msl_math.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

// Built with /fp:strict (no contraction): every operation below rounds where
// the original's instruction rounds; std::fma marks the fused ones.
namespace dw4::msl {

namespace {
std::int32_t high_word(double x) { return std::int32_t(std::bit_cast<std::uint64_t>(x) >> 32); }
std::uint32_t low_word(double x) { return std::uint32_t(std::bit_cast<std::uint64_t>(x)); }
double with_words(std::uint32_t high, std::uint32_t low) {
    return std::bit_cast<double>((std::uint64_t(high) << 32) | low);
}
double fmadd(double a, double c, double b) { return std::fma(a, c, b); }
double fmsub(double a, double c, double b) { return std::fma(a, c, -b); }
double fnmsub(double a, double c, double b) { return -std::fma(a, c, -b); }
// fctiwz: truncation toward zero, saturated.
std::int32_t fctiwz(double x) {
    if (!(x == x)) return std::numeric_limits<std::int32_t>::min();
    if (x >= 2147483647.0) return std::numeric_limits<std::int32_t>::max();
    if (x <= -2147483648.0) return std::numeric_limits<std::int32_t>::min();
    return std::int32_t(x);
}
} // namespace

// ---------------------------------------------------------------------------
// MSL math library (fdlibm 5.3 as compiled into the DOL, fused multiply-adds
// where CodeWarrior made them).
// ---------------------------------------------------------------------------
namespace {
// __kernel_cos 800A0FFC.
double kernel_cos(double x, double y) {
    const std::int32_t ix = high_word(x) & 0x7fffffff;
    if (ix < 0x3e400000 && fctiwz(x) == 0) return 1.0;
    const double z = x * x;
    double r = fmadd(-1.13596475577881948265e-11, z, 2.08757232129817482790e-09);
    r = fmadd(z, r, -2.75573143513906633035e-07);
    r = fmadd(z, r, 2.48015872894767294178e-05);
    r = fmadd(z, r, -1.38888888888741095749e-03);
    r = fmadd(z, r, 4.16666666666666019037e-02);
    r = z * r;
    if (ix < 0x3FD33333) return 1.0 - fmsub(0.5, z, fmsub(z, r, x * y));
    const double qx = ix > 0x3fe90000 ? 0.28125 : with_words(std::uint32_t(ix - 0x00200000), 0);
    const double xy = x * y;
    const double hz = fmsub(0.5, z, qx);
    const double zr = fmsub(z, r, xy);
    const double a = 1.0 - qx;
    return a - (hz - zr);
}

// __kernel_sin 800A1F44.
double kernel_sin(double x, double y, int iy) {
    const std::int32_t ix = high_word(x) & 0x7fffffff;
    if (ix < 0x3e400000 && fctiwz(x) == 0) return x;
    const double z = x * x;
    double r = fmadd(1.58969099521155010221e-10, z, -2.50507602534068634195e-08);
    const double v = z * x;
    r = fmadd(z, r, 2.75573137070700676789e-06);
    r = fmadd(z, r, -1.98412698298579493134e-04);
    r = fmadd(z, r, 8.33333333332248946124e-03);
    if (iy == 0) return fmadd(v, fmadd(z, r, -1.66666666666666324348e-01), x);
    const double vr = v * r;
    double t = fmsub(0.5, y, vr);
    t = fmsub(z, t, y);
    t = fnmsub(-1.66666666666666324348e-01, v, t);
    return x - t;
}

// __kernel_rem_pio2 800A10F0 (fdlibm 5.3's k_rem_pio2.c with prec 2, as
// __ieee754_rem_pio2 calls it): x[0..nx-1], 24-bit pieces of |x| scaled by
// 2^-e0, times 2/pi from the 24-bit digits of two_over_pi, reduced modulo 8;
// the remainder times pi/2 as y[0] + y[1]. Returns n & 7. The fused
// multiply-adds are CodeWarrior's (the products' sums, the 24-bit splits,
// the trim to below 8); the tables are fdlibm's (the DOL's equal them:
// 80413BC8, 80413D50, 80413D60).
int kernel_rem_pio2(const double* x, double* y, int e0, int nx) {
    static constexpr std::int32_t ipio2[66] = {
        0xA2F983, 0x6E4E44, 0x1529FC, 0x2757D1, 0xF534DD, 0xC0DB62, 0x95993C, 0x439041, 0xFE5163, 0xABDEBB, 0xC561B7,
        0x246E3A, 0x424DD2, 0xE00649, 0x2EEA09, 0xD1921C, 0xFE1DEB, 0x1CB129, 0xA73EE8, 0x8235F5, 0x2EBB44, 0x84E99C,
        0x7026B4, 0x5F7E41, 0x3991D6, 0x398353, 0x39F49C, 0x845F8B, 0xBDF928, 0x3B1FF8, 0x97FFDE, 0x05980F, 0xEF2F11,
        0x8B5A0A, 0x6D1F6D, 0x367ECF, 0x27CB09, 0xB74F46, 0x3F669E, 0x5FEA2D, 0x7527BA, 0xC7EBE5, 0xF17B3D, 0x0739F7,
        0x8A5292, 0xEA6BFB, 0x5FB11F, 0x8D5D08, 0x560330, 0x46FC7B, 0x6BABF0, 0xCFBC20, 0x9AF436, 0x1DA9E3, 0x91615E,
        0xE61B08, 0x659985, 0x5F14A0, 0x68408D, 0xFFD880, 0x4D7327, 0x310606, 0x1556CA, 0x73A8C9, 0x60E27B, 0xC08C6B,
    };
    static constexpr double PIo2[8] = {
        1.57079625129699707031e+00, 7.54978941586159635335e-08, 5.39030252995776476554e-15, 3.28200341580791294123e-22,
        1.27065575308067607349e-29, 1.22933308981111328932e-36, 2.73370053816464559624e-44, 2.16741683877804819444e-51,
    };
    constexpr double two24 = 1.67772160000000000000e+07, twon24 = 5.96046447753906250000e-08;
    constexpr int jk = 4; // init_jk[2]
    constexpr int jp = jk;
    std::int32_t iq[20]{};
    double f[20]{}, fq[20]{}, q[20]{};
    const int jx = nx - 1;
    int jv = (e0 - 3) / 24;
    if (jv < 0) jv = 0;
    int q0 = e0 - 24 * (jv + 1);
    // f[0..jx+jk] = ipio2[jv-jx .. jv+jk] (0 before the table).
    for (int i = 0, j = jv - jx; i <= jx + jk; ++i, ++j) f[i] = j < 0 ? 0.0 : double(ipio2[j]);
    for (int i = 0; i <= jk; ++i) {
        double fw = 0.0;
        for (int j = 0; j <= jx; ++j) fw = fmadd(x[j], f[jx + i - j], fw);
        q[i] = fw;
    }
    int jz = jk, n = 0, ih = 0;
    double z = 0.0;
    for (;;) {
        // q[] distilled into iq[], reversingly.
        z = q[jz];
        for (int i = 0, j = jz; j > 0; ++i, --j) {
            const double fw = double(fctiwz(twon24 * z));
            iq[i] = fctiwz(fnmsub(two24, fw, z));
            z = q[j - 1] + fw;
        }
        z = std::ldexp(z, q0);                            // scalbn 800A2824 (exact here)
        z = fnmsub(8.0, std::floor(z * 0.125), z);        // the integer part below 8 (floor 800A2650)
        n = fctiwz(z);
        z -= double(n);
        ih = 0;
        if (q0 > 0) { // iq[jz-1] decides n
            const std::int32_t i = iq[jz - 1] >> (24 - q0);
            n += i;
            iq[jz - 1] -= i << (24 - q0);
            ih = iq[jz - 1] >> (23 - q0);
        } else if (q0 == 0) {
            ih = iq[jz - 1] >> 23;
        } else if (z >= 0.5) {
            ih = 2;
        }
        if (ih > 0) { // q > 0.5: 1 - q
            n += 1;
            int carry = 0;
            for (int i = 0; i < jz; ++i) {
                const std::int32_t j = iq[i];
                if (carry == 0) {
                    if (j != 0) {
                        carry = 1;
                        iq[i] = 0x1000000 - j;
                    }
                } else {
                    iq[i] = 0xffffff - j;
                }
            }
            if (q0 == 1) iq[jz - 1] &= 0x7fffff;
            else if (q0 == 2) iq[jz - 1] &= 0x3fffff;
            if (ih == 2) {
                z = 1.0 - z;
                if (carry != 0) z -= std::ldexp(1.0, q0);
            }
        }
        // More of 2/pi's digits when the result so far is 0.
        if (z == 0.0) {
            std::int32_t j = 0;
            for (int i = jz - 1; i >= jk; --i) j |= iq[i];
            if (j == 0) {
                int k = 1;
                while (iq[jk - k] == 0) ++k;
                for (int i = jz + 1; i <= jz + k; ++i) {
                    f[jx + i] = double(ipio2[jv + i]);
                    double fw = 0.0;
                    for (int jj = 0; jj <= jx; ++jj) fw = fmadd(x[jj], f[jx + i - jj], fw);
                    q[i] = fw;
                }
                jz += k;
                continue;
            }
        }
        break;
    }
    // The zero terms chopped off, or z broken into 24-bit pieces.
    if (z == 0.0) {
        jz -= 1;
        q0 -= 24;
        while (iq[jz] == 0) {
            --jz;
            q0 -= 24;
        }
    } else {
        z = std::ldexp(z, -q0);
        if (z >= two24) {
            const double fw = double(fctiwz(twon24 * z));
            iq[jz] = fctiwz(fnmsub(two24, fw, z));
            jz += 1;
            q0 += 24;
            iq[jz] = fctiwz(fw);
        } else {
            iq[jz] = fctiwz(z);
        }
    }
    // The 24-bit pieces as doubles, times pi/2 in pieces.
    double fw = std::ldexp(1.0, q0);
    for (int i = jz; i >= 0; --i) {
        q[i] = fw * double(iq[i]);
        fw *= twon24;
    }
    for (int i = jz; i >= 0; --i) {
        fw = 0.0;
        for (int k = 0; k <= jp && k <= jz - i; ++k) fw = fmadd(PIo2[k], q[i + k], fw);
        fq[jz - i] = fw;
    }
    // prec 2: y[0] + y[1].
    fw = 0.0;
    for (int i = jz; i >= 0; --i) fw += fq[i];
    y[0] = ih == 0 ? fw : -fw;
    fw = fq[0] - fw;
    for (int i = 1; i <= jz; ++i) fw += fq[i];
    y[1] = ih == 0 ? fw : -fw;
    return n & 7;
}

// __ieee754_rem_pio2 800A0C5C: x - n pi/2 as y[0] + y[1], returns n.
int rem_pio2(double x, double& y0, double& y1) {
    constexpr double pio2_1 = 1.57079632673412561417e+00, pio2_1t = 6.07710050650619224932e-11;
    constexpr double pio2_2 = 6.07710050630396597660e-11, pio2_2t = 2.02226624879595063154e-21;
    constexpr double pio2_3 = 2.02226624871116645580e-21, pio2_3t = 8.47842766036889956997e-32;
    constexpr double invpio2 = 6.36619772367581382433e-01;
    static constexpr std::int32_t npio2_hw[32] = {
        0x3FF921FB, 0x400921FB, 0x4012D97C, 0x401921FB, 0x401F6A7A, 0x4022D97C, 0x4025FDBB, 0x402921FB,
        0x402C463A, 0x402F6A7A, 0x4031475C, 0x4032D97C, 0x40346B9C, 0x4035FDBB, 0x40378FDB, 0x403921FB,
        0x403AB41B, 0x403C463A, 0x403DD85A, 0x403F6A7A, 0x40407E4C, 0x4041475C, 0x4042106C, 0x4042D97C,
        0x4043A28C, 0x40446B9C, 0x404534AC, 0x4045FDBB, 0x4046C6CB, 0x40478FDB, 0x404858EB, 0x404921FB,
    };
    const std::int32_t hx = high_word(x), ix = hx & 0x7fffffff;
    if (ix <= 0x3fe921fb) {
        y0 = x;
        y1 = 0.0;
        return 0;
    }
    if (ix < 0x4002d97c) { // |x| < 3pi/4
        if (hx > 0) {
            double z = x - pio2_1;
            if (ix != 0x3ff921fb) {
                y0 = z - pio2_1t;
                y1 = (z - y0) - pio2_1t;
            } else {
                z = z - pio2_2;
                y0 = z - pio2_2t;
                y1 = (z - y0) - pio2_2t;
            }
            return 1;
        }
        double z = pio2_1 + x;
        if (ix != 0x3ff921fb) {
            y0 = pio2_1t + z;
            y1 = pio2_1t + (z - y0);
        } else {
            z = z + pio2_2;
            y0 = pio2_2t + z;
            y1 = pio2_2t + (z - y0);
        }
        return -1;
    }
    if (ix <= 0x413921fb) { // |x| <= 2^20 pi/2: medium size
        const double t = std::fabs(x);
        const int n = fctiwz(fmadd(invpio2, t, 0.5));
        const double fn = double(n);
        double r = fnmsub(pio2_1, fn, t);
        double w = pio2_1t * fn;
        if (n < 32 && ix != npio2_hw[n - 1]) {
            y0 = r - w;
        } else {
            const std::int32_t j = ix >> 20;
            y0 = r - w;
            std::int32_t i = j - ((high_word(y0) >> 20) & 0x7ff);
            if (i > 16) { // second iteration, good to 118 bits
                double tt = r;
                w = pio2_2 * fn;
                r = tt - w;
                w = fmsub(pio2_2t, fn, (tt - r) - w);
                y0 = r - w;
                i = j - ((high_word(y0) >> 20) & 0x7ff);
                if (i > 49) { // third iteration, 151 bits
                    tt = r;
                    w = pio2_3 * fn;
                    r = tt - w;
                    w = fmsub(pio2_3t, fn, (tt - r) - w);
                    y0 = r - w;
                }
            }
        }
        y1 = (r - y0) - w;
        if (hx < 0) {
            y0 = -y0;
            y1 = -y1;
            return -n;
        }
        return n;
    }
    if (ix >= 0x7ff00000) {
        y0 = y1 = x - x;
        return 0;
    }
    // |x| beyond 2^20 pi/2: z = |x| scaled to [2^23, 2^24), cut into three
    // 24-bit pieces (the last ones 0 dropped), reduced by __kernel_rem_pio2.
    const std::int32_t e0 = (ix >> 20) - 1046; // ilogb(z) - 23
    double z = with_words(std::uint32_t(ix - (e0 << 20)), low_word(x));
    double tx[3];
    for (int i = 0; i < 2; ++i) {
        tx[i] = double(fctiwz(z));
        z = (z - tx[i]) * 1.67772160000000000000e+07;
    }
    tx[2] = z;
    int nx = 3;
    while (tx[nx - 1] == 0.0) --nx;
    double y[2];
    const int n = kernel_rem_pio2(tx, y, e0, nx);
    if (hx < 0) {
        y0 = -y[0];
        y1 = -y[1];
        return -n;
    }
    y0 = y[0];
    y1 = y[1];
    return n;
}
} // namespace

double cos(double x) {
    const std::int32_t ix = high_word(x) & 0x7fffffff;
    if (ix <= 0x3fe921fb) return kernel_cos(x, 0.0);
    if (ix >= 0x7ff00000) return x - x;
    double y0 = 0.0, y1 = 0.0;
    switch (rem_pio2(x, y0, y1) & 3) {
    case 0: return kernel_cos(y0, y1);
    case 1: return -kernel_sin(y0, y1, 1);
    case 2: return -kernel_cos(y0, y1);
    default: return kernel_sin(y0, y1, 1);
    }
}

double sin(double x) {
    const std::int32_t ix = high_word(x) & 0x7fffffff;
    if (ix <= 0x3fe921fb) return kernel_sin(x, 0.0, 0);
    if (ix >= 0x7ff00000) return x - x;
    double y0 = 0.0, y1 = 0.0;
    switch (rem_pio2(x, y0, y1) & 3) {
    case 0: return kernel_sin(y0, y1, 1);
    case 1: return kernel_cos(y0, y1);
    case 2: return -kernel_sin(y0, y1, 1);
    default: return -kernel_cos(y0, y1);
    }
}

double asin(double x) {
    constexpr double pio2_hi = 1.57079632679489655800e+00, pio2_lo = 6.12323399573676603587e-17;
    constexpr double pio4_hi = 7.85398163397448278999e-01;
    constexpr double pS0 = 1.66666666666666657415e-01, pS1 = -3.25565818622400915405e-01,
                     pS2 = 2.01212532134862925881e-01, pS3 = -4.00555345006794114027e-02,
                     pS4 = 7.91534994289814532176e-04, pS5 = 3.47933107596021167570e-05;
    constexpr double qS1 = -2.40339491173441421878e+00, qS2 = 2.02094576023350569471e+00,
                     qS3 = -6.88283971605453293030e-01, qS4 = 7.70381505559019352791e-02;
    const std::int32_t hx = high_word(x), ix = hx & 0x7fffffff;
    if (ix >= 0x3ff00000) {
        if (((ix - 0x3ff00000) | std::int32_t(low_word(x))) == 0) return fmadd(pio2_hi, x, pio2_lo * x);
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (ix < 0x3fe00000) { // |x| < 0.5
        if (ix < 0x3e400000 && 1.0e300 + x > 1.0) return x;
        const double t = x * x;
        double p = fmadd(pS5, t, pS4);
        p = fmadd(t, p, pS3);
        double q = fmadd(qS4, t, qS3);
        p = fmadd(t, p, pS2);
        q = fmadd(t, q, qS2);
        p = fmadd(t, p, pS1);
        q = fmadd(t, q, qS1);
        p = fmadd(t, p, pS0);
        q = fmadd(t, q, 1.0);
        p = t * p;
        return fmadd(x, p / q, x);
    }
    // 1 > |x| >= 0.5
    const double w = 1.0 - std::fabs(x);
    const double t = 0.5 * w;
    double p = fmadd(pS5, t, pS4);
    double q = fmadd(qS4, t, qS3);
    p = fmadd(t, p, pS3);
    q = fmadd(t, q, qS2);
    p = fmadd(t, p, pS2);
    q = fmadd(t, q, qS1);
    p = fmadd(t, p, pS1);
    q = fmadd(t, q, 1.0);
    p = fmadd(t, p, pS0);
    p = t * p;
    const double s = std::sqrt(t); // __ieee754_sqrt 800A2D34: correctly rounded
    double result;
    if (ix >= 0x3FEF3333) { // |x| > 0.975
        const double ww = p / q;
        result = pio2_hi - fmsub(2.0, fmadd(s, ww, s), pio2_lo);
    } else {
        const double df = with_words(std::uint32_t(high_word(s)), 0);
        const double c = fnmsub(df, df, t) / (s + df);
        const double r = p / q;
        const double two_s = 2.0 * s;
        const double pp = fmsub(two_s, r, fnmsub(2.0, c, pio2_lo));
        const double qq = fnmsub(2.0, df, pio4_hi);
        result = pio4_hi - (pp - qq);
    }
    return hx > 0 ? result : -result;
}

double acos(double x) {
    constexpr double pi = 3.14159265358979311600e+00, pio2_hi = 1.57079632679489655800e+00,
                     pio2_lo = 6.12323399573676603587e-17;
    constexpr double pS0 = 1.66666666666666657415e-01, pS1 = -3.25565818622400915405e-01,
                     pS2 = 2.01212532134862925881e-01, pS3 = -4.00555345006794114027e-02,
                     pS4 = 7.91534994289814532176e-04, pS5 = 3.47933107596021167570e-05;
    constexpr double qS1 = -2.40339491173441421878e+00, qS2 = 2.02094576023350569471e+00,
                     qS3 = -6.88283971605453293030e-01, qS4 = 7.70381505559019352791e-02;
    const std::int32_t hx = high_word(x), ix = hx & 0x7fffffff;
    if (ix >= 0x3ff00000) { // |x| >= 1
        if (((ix - 0x3ff00000) | std::int32_t(low_word(x))) == 0) return hx > 0 ? 0.0 : pi;
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (ix < 0x3fe00000) { // |x| < 0.5
        if (ix <= 0x3c600000) return pio2_hi;
        const double z = x * x;
        double p = fmadd(pS5, z, pS4);
        p = fmadd(z, p, pS3);
        double q = fmadd(qS4, z, qS3);
        p = fmadd(z, p, pS2);
        q = fmadd(z, q, qS2);
        p = fmadd(z, p, pS1);
        q = fmadd(z, q, qS1);
        p = fmadd(z, p, pS0);
        q = fmadd(z, q, 1.0);
        p = z * p;
        const double r = p / q;
        return pio2_hi - (x - fnmsub(x, r, pio2_lo));
    }
    if (hx < 0) { // x < -0.5
        const double z = 0.5 * (1.0 + x);
        const double s = std::sqrt(z); // __ieee754_sqrt: correctly rounded
        double p = fmadd(pS5, z, pS4);
        p = fmadd(z, p, pS3);
        double q = fmadd(qS4, z, qS3);
        p = fmadd(z, p, pS2);
        q = fmadd(z, q, qS2);
        p = fmadd(z, p, pS1);
        q = fmadd(z, q, qS1);
        p = fmadd(z, p, pS0);
        q = fmadd(z, q, 1.0);
        p = z * p;
        const double r = p / q;
        const double w = fmsub(r, s, pio2_lo);
        return fnmsub(2.0, s + w, pi);
    }
    // x > 0.5
    const double z = 0.5 * (1.0 - x);
    const double s = std::sqrt(z);
    const double df = with_words(std::uint32_t(high_word(s)), 0);
    double p = fmadd(pS5, z, pS4);
    p = fmadd(z, p, pS3);
    const double c_top = fnmsub(df, df, z);
    p = fmadd(z, p, pS2);
    double q = fmadd(qS4, z, qS3);
    p = fmadd(z, p, pS1);
    q = fmadd(z, q, qS2);
    p = fmadd(z, p, pS0);
    q = fmadd(z, q, qS1);
    const double sum = s + df;
    p = z * p;
    q = fmadd(z, q, 1.0);
    const double c = c_top / sum;
    const double r = p / q;
    const double w = fmadd(r, s, c);
    return 2.0 * (df + w);
}

double atan(double x) {
    static constexpr double atanhi[4] = {4.63647609000806093515e-01, 7.85398163397448278999e-01,
                                         9.82793723247329054082e-01, 1.57079632679489655800e+00};
    static constexpr double atanlo[4] = {2.26987774529616870924e-17, 3.06161699786838301793e-17,
                                         1.39033110312309984516e-17, 6.12323399573676603587e-17};
    static constexpr double aT[11] = {3.33333333333329318027e-01, -1.99999999998764832476e-01,
                                      1.42857142725034663711e-01, -1.11111104054623557880e-01,
                                      9.09088713343650656196e-02, -7.69187620504482999495e-02,
                                      6.66107313738753120669e-02, -5.83357013379057348645e-02,
                                      4.97687799461593236017e-02, -3.65315727442169155270e-02,
                                      1.62858201153657823623e-02};
    const std::int32_t hx = high_word(x), ix = hx & 0x7fffffff;
    int id;
    if (ix >= 0x44100000) { // |x| >= 2^66
        if (ix > 0x7ff00000 || (ix == 0x7ff00000 && low_word(x) != 0)) return x + x;
        if (hx > 0) return atanhi[3] + atanlo[3];
        return -atanhi[3] - atanlo[3];
    }
    if (ix < 0x3fdc0000) { // |x| < 0.4375
        if (ix < 0x3e200000 && 1.0e300 + x > 1.0) return x;
        id = -1;
    } else {
        const double ax = std::fabs(x);
        if (ix < 0x3ff30000) {
            if (ix < 0x3fe60000) { // 7/16 <= |x| < 11/16
                id = 0;
                x = fmsub(2.0, ax, 1.0) / (2.0 + ax);
            } else { // 11/16 <= |x| < 19/16
                id = 1;
                x = (ax - 1.0) / (1.0 + ax);
            }
        } else if (ix < 0x40038000) { // |x| < 2.4375
            id = 2;
            x = (ax - 1.5) / fmadd(1.5, ax, 1.0);
        } else { // 2.4375 <= |x| < 2^66
            id = 3;
            x = -1.0 / ax;
        }
    }
    const double z = x * x;
    const double w = z * z;
    double s1 = fmadd(w, aT[10], aT[8]);
    double s2 = fmadd(w, aT[9], aT[7]);
    s1 = fmadd(w, s1, aT[6]);
    s2 = fmadd(w, s2, aT[5]);
    s1 = fmadd(w, s1, aT[4]);
    s2 = fmadd(w, s2, aT[3]);
    s1 = fmadd(w, s1, aT[2]);
    s2 = fmadd(w, s2, aT[1]);
    s1 = fmadd(w, s1, aT[0]);
    s2 = w * s2;
    s1 = z * s1;
    if (id < 0) return fnmsub(x, s1 + s2, x);
    const double result = atanhi[id] - (fmsub(x, s1 + s2, atanlo[id]) - x);
    return hx < 0 ? -result : result;
}

double atan2(double y, double x) {
    constexpr double pi = 3.1415926535897931160E+00, pi_lo = 1.2246467991473531772E-16;
    constexpr double pi_o_2 = 1.5707963267948965580E+00, pi_o_4 = 7.8539816339744827900E-01;
    constexpr double three_pi_o_4 = 2.356194490192344836998;
    const std::int32_t hx = high_word(x), hy = high_word(y);
    const std::uint32_t lx = low_word(x), ly = low_word(y);
    const std::int32_t ix = hx & 0x7fffffff, iy = hy & 0x7fffffff;
    if (std::uint32_t(ix | ((lx | (0u - lx)) >> 31)) > 0x7ff00000u ||
        std::uint32_t(iy | ((ly | (0u - ly)) >> 31)) > 0x7ff00000u)
        return x + y; // NaN
    if (((hx - 0x3ff00000) | std::int32_t(lx)) == 0) return atan(y); // x = 1.0
    const int m = ((hy >> 31) & 1) | ((hx >> 30) & 2);
    if ((iy | std::int32_t(ly)) == 0) { // y = 0
        switch (m) {
        case 0:
        case 1: return y;
        case 2: return pi;
        default: return -pi;
        }
    }
    if ((ix | std::int32_t(lx)) == 0) return hy < 0 ? -pi_o_2 : pi_o_2;
    if (ix == 0x7ff00000) {
        if (iy == 0x7ff00000) {
            switch (m) {
            case 0: return pi_o_4;
            case 1: return -pi_o_4;
            case 2: return three_pi_o_4;
            default: return -three_pi_o_4;
            }
        }
        switch (m) {
        case 0: return 0.0;
        case 1: return -0.0;
        case 2: return pi;
        default: return -pi;
        }
    }
    if (iy == 0x7ff00000) return hy < 0 ? -pi_o_2 : pi_o_2;
    const std::int32_t k = (iy - ix) >> 20;
    double z;
    if (k > 60) z = pi_o_2; // |y / x| > 2^60
    else if (hx < 0 && k < -60) z = 0.0;
    else z = atan(std::fabs(y / x));
    switch (m) {
    case 0: return z;
    case 1: return -z;
    case 2: return pi - (z - pi_lo);
    default: return (z - pi_lo) - pi;
    }
}


namespace {
// The bit patterns the routines below build with __HI / __LO.
double with_high(double x, std::uint32_t high) { return with_words(high, low_word(x)); }
double without_low(double x) { return with_words(std::uint32_t(high_word(x)), 0); }

// __kernel_tan 800A1FE4 (fdlibm 5.3's, before the 2004 rework).
double kernel_tan(double x, double y, int iy) {
    static constexpr double T[13] = {
        3.33333333333334091986e-01, 1.33333333333201242699e-01, 5.39682539762260521377e-02,
        2.18694882948595424599e-02, 8.86323982359930005737e-03, 3.59207910759131235356e-03,
        1.45620945432529025516e-03, 5.88041240820264096874e-04, 2.46463134818469906812e-04,
        7.81794442939557092300e-05, 7.14072491382608190305e-05, -1.85586374855275456654e-05,
        2.59073051863633712884e-05,
    };
    constexpr double pio4 = 7.85398163397448278999e-01, pio4lo = 3.06161699786838301793e-17;
    const std::int32_t hx = high_word(x), ix = hx & 0x7fffffff;
    if (ix < 0x3e300000 && fctiwz(x) == 0) { // |x| < 2^-28
        if (((ix | std::int32_t(low_word(x))) | (iy + 1)) == 0) return 1.0 / std::fabs(x);
        return iy == 1 ? x : -1.0 / x;
    }
    if (ix >= 0x3FE59428) { // |x| >= 0.6744
        if (hx < 0) {
            x = -x;
            y = -y;
        }
        const double z = pio4 - x;
        const double w = pio4lo - y;
        x = z + w;
        y = 0.0;
    }
    const double z = x * x;
    const double w = z * z;
    const double s = z * x;
    double odd = fmadd(w, T[12], T[10]);
    const double even9 = fmadd(w, T[11], T[9]);
    odd = fmadd(w, odd, T[8]);
    const double even7 = fmadd(w, even9, T[7]);
    odd = fmadd(w, odd, T[6]);
    const double even5 = fmadd(w, even7, T[5]);
    odd = fmadd(w, odd, T[4]);
    const double even3 = fmadd(w, even5, T[3]);
    odd = fmadd(w, odd, T[2]);
    const double r1 = fmadd(w, even3, T[1]);
    const double v = z * odd;
    double r = fmadd(z, fmadd(s, r1 + v, y), y);
    r = fmadd(T[0], s, r);
    const double sum = x + r;
    if (ix >= 0x3FE59428) {
        const double fv = double(iy);
        const double sign = double(1 - ((hx >> 30) & 2));
        return sign * fnmsub(2.0, x - (sum * sum / (sum + fv) - r), fv);
    }
    if (iy == 1) return sum;
    // -1 / (x + r) accurately.
    const double zz = without_low(sum);
    const double vv = r - (zz - x);
    const double a = -1.0 / sum;
    const double t = without_low(a);
    const double ss = fmadd(t, zz, 1.0);
    return fmadd(a, fmadd(t, vv, ss), t);
}

// __ieee754_log 800A00A0.
double ieee_log(double x) {
    constexpr double ln2_hi = 6.93147180369123816490e-01, ln2_lo = 1.90821492927058770002e-10;
    constexpr double two54 = 1.80143985094819840000e+16;
    constexpr double Lg1 = 6.666666666666735130e-01, Lg2 = 3.999999999940941908e-01, Lg3 = 2.857142874366239149e-01,
                     Lg4 = 2.222219843214978396e-01, Lg5 = 1.818357216161805012e-01, Lg6 = 1.531383769920937332e-01,
                     Lg7 = 1.479819860511658591e-01;
    std::int32_t hx = high_word(x);
    const std::uint32_t lx = low_word(x);
    int k = 0;
    if (hx < 0x00100000) { // x < 2^-1022
        if (((hx & 0x7fffffff) | std::int32_t(lx)) == 0) return -std::numeric_limits<double>::infinity(); // log(+-0) = -two54 / 0
        if (hx < 0) return std::numeric_limits<double>::quiet_NaN();               // log(-#) = (x - x) / 0
        k -= 54;
        x *= two54;
        hx = high_word(x);
    }
    if (hx >= 0x7ff00000) return x + x;
    k += (hx >> 20) - 1023;
    hx &= 0x000fffff;
    const std::int32_t i = (hx + 0x95f64) & 0x100000;
    x = with_high(x, std::uint32_t(hx | (i ^ 0x3ff00000))); // x or x / 2 normalized
    k += i >> 20;
    const double f = x - 1.0;
    if ((0x000fffff & (2 + hx)) < 3) { // |f| < 2^-20
        if (f == 0.0) {
            if (k == 0) return 0.0;
            const double dk = double(k);
            return fmadd(ln2_hi, dk, ln2_lo * dk);
        }
        const double R = fnmsub(0.33333333333333333, f, 0.5) * (f * f);
        if (k == 0) return f - R;
        const double dk = double(k);
        return fmsub(ln2_hi, dk, fnmsub(ln2_lo, dk, R) - f);
    }
    const double s = f / (2.0 + f);
    const double dk = double(k);
    const double z = s * s;
    const double w = z * z;
    std::int32_t ii = hx - 0x6147a;
    const std::int32_t j = 0x6b851 - hx;
    const double t75 = fmadd(Lg7, w, Lg5);
    const double t64 = fmadd(Lg6, w, Lg4);
    const double t753 = fmadd(w, t75, Lg3);
    const double t642 = fmadd(w, t64, Lg2);
    const double t7531 = fmadd(w, t753, Lg1);
    const double t1 = w * t642;
    const double t2 = z * t7531;
    ii |= j;
    const double R = t2 + t1;
    if (ii > 0) {
        const double hfsq = (0.5 * f) * f;
        if (k == 0) return f - fnmsub(s, hfsq + R, hfsq);
        return fmsub(ln2_hi, dk, (hfsq - fmadd(s, hfsq + R, ln2_lo * dk)) - f);
    }
    if (k == 0) return fnmsub(s, f - R, f);
    return fmsub(ln2_hi, dk, fmsub(s, f - R, ln2_lo * dk) - f);
}
} // namespace

double tan(double x) {
    const std::int32_t ix = high_word(x) & 0x7fffffff;
    if (ix <= 0x3fe921fb) return kernel_tan(x, 0.0, 1);
    if (ix >= 0x7ff00000) return x - x;
    double y0 = 0.0, y1 = 0.0;
    const int n = rem_pio2(x, y0, y1);
    return kernel_tan(y0, y1, 1 - ((n & 1) << 1));
}

double exp(double x) {
    constexpr double halF[2] = {0.5, -0.5};
    constexpr double ln2HI[2] = {6.93147180369123816490e-01, -6.93147180369123816490e-01};
    constexpr double ln2LO[2] = {1.90821492927058770002e-10, -1.90821492927058770002e-10};
    constexpr double o_threshold = 7.09782712893383973096e+02, u_threshold = -7.45133219101941108420e+02;
    constexpr double invln2 = 1.44269504088896338700e+00, twom1000 = 9.33263618503218878990e-302;
    constexpr double P1 = 1.66666666666666019037e-01, P2 = -2.77777777770155933842e-03, P3 = 6.61375632143793436117e-05,
                     P4 = -1.65339022054652515390e-06, P5 = 4.13813679705723846039e-08;
    const std::uint32_t whole = std::uint32_t(high_word(x));
    const int xsb = int(whole >> 31);
    const std::uint32_t hx = whole & 0x7fffffff;
    if (hx >= 0x40862E42) { // |x| >= 709.78
        if (hx >= 0x7ff00000) {
            if (((hx & 0xfffff) | low_word(x)) != 0) return x + x; // NaN
            return xsb == 0 ? x : 0.0;                           // exp(+-inf) = inf, 0
        }
        if (x > o_threshold) return std::numeric_limits<double>::infinity();
        if (x < u_threshold) return 0.0;
    }
    double hi = 0.0, lo = 0.0;
    int k = 0;
    if (hx > 0x3fd62e42) {     // |x| > 0.5 ln2
        if (hx < 0x3FF0A2B2) { // and |x| < 1.5 ln2
            hi = x - ln2HI[xsb];
            lo = ln2LO[xsb];
            k = 1 - xsb - xsb;
        } else {
            k = fctiwz(fmadd(invln2, x, halF[xsb]));
            const double t = double(k);
            hi = fnmsub(t, ln2HI[0], x); // x - t * ln2HI, fused
            lo = t * ln2LO[0];
        }
        x = hi - lo;
    } else if (hx < 0x3e300000) { // |x| < 2^-28
        if (1.0e300 + x > 1.0) return 1.0 + x;
    }
    const double t = x * x;
    double p = fmadd(P5, t, P4);
    p = fmadd(t, p, P3);
    p = fmadd(t, p, P2);
    p = fmadd(t, p, P1);
    const double c = fnmsub(t, p, x);
    if (k == 0) return 1.0 - ((x * c) / (c - 2.0) - x);
    const double y = 1.0 - ((lo - (x * c) / (2.0 - c)) - hi);
    if (k >= -1021) return with_high(y, std::uint32_t(high_word(y) + k * 0x100000));
    return twom1000 * with_high(y, std::uint32_t(high_word(y) + (k + 1000) * 0x100000));
}

double log(double x) { return ieee_log(x); }

double log10(double x) {
    constexpr double two54 = 1.80143985094819840000e+16, ivln10 = 4.34294481903251816668e-01;
    constexpr double log10_2hi = 3.01029995663611771306e-01, log10_2lo = 3.69423907715893078616e-13;
    std::int32_t hx = high_word(x);
    const std::uint32_t lx = low_word(x);
    int k = 0;
    if (hx < 0x00100000) {
        if (((hx & 0x7fffffff) | std::int32_t(lx)) == 0) return -std::numeric_limits<double>::infinity();
        if (hx < 0) return std::numeric_limits<double>::quiet_NaN();
        k -= 54;
        x *= two54;
        hx = high_word(x);
    }
    if (hx >= 0x7ff00000) return x + x;
    k += (hx >> 20) - 1023;
    const int i = int(std::uint32_t(k) >> 31);
    hx = (hx & 0x000fffff) | ((0x3ff - i) << 20);
    const double y = double(k + i);
    x = with_high(x, std::uint32_t(hx));
    const double z = fmadd(log10_2lo, y, ivln10 * ieee_log(x));
    return fmadd(log10_2hi, y, z);
}

double pow(double x, double y) {
    constexpr double bp[2] = {1.0, 1.5}, dp_h[2] = {0.0, 5.84962487220764160156e-01};
    constexpr double dp_l[2] = {0.0, 1.35003920212974897128e-08};
    constexpr double two53 = 9007199254740992.0, inf = std::numeric_limits<double>::infinity();
    constexpr double L1 = 5.99999999999994648725e-01, L2 = 4.28571428578550184252e-01, L3 = 3.33333329818377432918e-01,
                     L4 = 2.72728123808534006489e-01, L5 = 2.30660745775561754067e-01, L6 = 2.06975017800338417784e-01;
    constexpr double P1 = 1.66666666666666019037e-01, P2 = -2.77777777770155933842e-03, P3 = 6.61375632143793436117e-05,
                     P4 = -1.65339022054652515390e-06, P5 = 4.13813679705723846039e-08;
    constexpr double lg2 = 6.93147180559945286227e-01, lg2_h = 6.93147182464599609375e-01;
    constexpr double lg2_l = -1.90465429995776804525e-09, ovt = 8.0085662595372944372e-17;
    constexpr double cp = 9.61796693925975554329e-01, cp_h = 9.61796700954437255859e-01, cp_l = -7.02846165095275826516e-09;
    constexpr double ivln2 = 1.44269504088896338700e+00, ivln2_h = 1.44269502162933349609e+00;
    constexpr double ivln2_l = 1.92596299112661746887e-08;
    const std::int32_t hx = high_word(x), hy = high_word(y);
    const std::uint32_t lx = low_word(x), ly = low_word(y);
    std::int32_t ix = hx & 0x7fffffff;
    const std::int32_t iy = hy & 0x7fffffff;
    if ((iy | std::int32_t(ly)) == 0) return 1.0; // x ** 0
    if (ix > 0x7ff00000 || (ix == 0x7ff00000 && lx != 0) || iy > 0x7ff00000 || (iy == 0x7ff00000 && ly != 0))
        return x + y; // NaN
    // yisint (x < 0): 0 y is no integer, 1 an odd integer, 2 an even one.
    int yisint = 0;
    if (hx < 0) {
        if (iy >= 0x43400000) {
            yisint = 2;
        } else if (iy >= 0x3ff00000) {
            const int k = (iy >> 20) - 0x3ff;
            if (k > 20) {
                const std::uint32_t j = ly >> (52 - k);
                if ((j << (52 - k)) == ly) yisint = 2 - int(j & 1);
            } else if (ly == 0) {
                const std::int32_t j = iy >> (20 - k);
                if ((j << (20 - k)) == iy) yisint = 2 - int(j & 1);
            }
        }
    }
    if (ly == 0) {
        if (iy == 0x7ff00000) { // y = +-inf
            if (((ix - 0x3ff00000) | std::int32_t(lx)) == 0) return std::numeric_limits<double>::quiet_NaN(); // y - y
            if (ix >= 0x3ff00000) return hy >= 0 ? y : 0.0;
            return hy < 0 ? -y : 0.0;
        }
        if (iy == 0x3ff00000) return hy < 0 ? 1.0 / x : x;   // y = +-1
        if (hy == 0x40000000) return x * x;                   // y = 2
        if (hy == 0x3fe00000 && hx >= 0) return std::sqrt(x); // y = 0.5: __ieee754_sqrt 800A2D34 (correctly rounded)
    }
    double ax = std::fabs(x);
    if (lx == 0 && (ix == 0x7ff00000 || ix == 0 || ix == 0x3ff00000)) { // x = +-0, +-inf, +-1
        double z = ax;
        if (hy < 0) z = 1.0 / z;
        if (hx < 0) {
            if (((ix - 0x3ff00000) | yisint) == 0) z = std::numeric_limits<double>::quiet_NaN(); // (-1) ** no integer
            else if (yisint == 1) z = -z;
        }
        return z;
    }
    int n = (hx >> 31) + 1;
    if ((n | yisint) == 0) return std::numeric_limits<double>::quiet_NaN(); // (x < 0) ** no integer (errno EDOM)
    const double s = (n | (yisint - 1)) == 0 ? -1.0 : 1.0;                    // (x < 0) ** odd integer
    double t1, t2;
    if (iy > 0x41e00000) {     // |y| > 2^31
        if (iy > 0x43f00000) { // |y| > 2^64
            if (ix <= 0x3fefffff) return hy < 0 ? inf : 0.0; // huge * huge, tiny * tiny
            if (ix >= 0x3ff00000) return hy > 0 ? inf : 0.0;
        }
        // (fdlibm 5.3 and the DOL: unsigned, also for a negative x and an
        // odd integer y; 800A0784 loads the constant and returns.)
        if (ix < 0x3fefffff) return hy < 0 ? inf : 0.0;
        if (ix > 0x3ff00000) return hy > 0 ? inf : 0.0;
        // |1 - x| <= 2^-20: log(x) by x - x^2 / 2 + x^3 / 3 - x^4 / 4 (MSL's fdlibm takes x - 1 here where
        // fdlibm 5.3 has |x| - 1).
        const double t = x - 1.0;
        const double w = (t * t) * fnmsub(t, fnmsub(0.25, t, 0.3333333333333333333333), 0.5);
        const double u = ivln2_h * t;
        const double v = fmsub(ivln2_l, t, ivln2 * w);
        t1 = without_low(u + v);
        t2 = v - (t1 - u);
    } else {
        n = 0;
        if (ix < 0x00100000) { // subnormal x
            ax *= two53;
            n -= 53;
            ix = high_word(ax);
        }
        n += (ix >> 20) - 0x3ff;
        const std::int32_t j = ix & 0x000fffff;
        ix = j | 0x3ff00000;
        int k = 0;
        if (j <= 0x3988E) {
            k = 0; // |x| < sqrt(3/2)
        } else if (j < 0xBB67A) {
            k = 1; // |x| < sqrt(3)
        } else {
            k = 0;
            n += 1;
            ix -= 0x00100000;
        }
        ax = with_high(ax, std::uint32_t(ix));
        // ss = s_h + s_l = (x - 1) / (x + 1) or (x - 1.5) / (x + 1.5)
        const double u = ax - bp[k];
        const double v = 1.0 / (ax + bp[k]);
        const double ss = u * v;
        const double s_h = without_low(ss);
        const double t_h0 = with_words(std::uint32_t(((ix >> 1) | 0x20000000) + 0x00080000 + (k << 18)), 0);
        const double t_l0 = ax - (t_h0 - bp[k]);
        const double s_l = v * fnmsub(s_h, t_l0, fnmsub(s_h, t_h0, u));
        // log(ax)
        const double s2 = ss * ss;
        double r = fmadd(L6, s2, L5);
        r = fmadd(s2, r, L4);
        r = fmadd(s2, r, L3);
        r = fmadd(s2, r, L2);
        r = fmadd(s2, r, L1);
        r = (s2 * s2) * r;
        r = fmadd(s_l, s_h + ss, r);
        const double sh2 = s_h * s_h;
        const double t_h = without_low((3.0 + sh2) + r);
        const double t_l = r - ((t_h - 3.0) - sh2);
        // u + v = ss * (1 + ...)
        const double uu = s_h * t_h;
        const double vv = fmadd(s_l, t_h, t_l * ss);
        // 2 / (3 log2) * (ss + ...)
        const double p_h = without_low(uu + vv);
        const double p_l = vv - (p_h - uu);
        const double z_h = cp_h * p_h;
        const double z_l = dp_l[k] + fmadd(cp_l, p_h, cp * p_l);
        // log2(ax) = (ss + ...) * 2 / (3 log2) = n + dp_h + z_h + z_l
        const double t = double(n);
        t1 = without_low(t + ((z_h + z_l) + dp_h[k]));
        t2 = z_l - (((t1 - t) - dp_h[k]) - z_h);
    }
    // (y1 + y2) * (t1 + t2), y1 = y with its low word cleared
    const double y1 = without_low(y);
    const double p_l = fmadd(t1, y - y1, y * t2);
    double p_h = y1 * t1;
    double z = p_l + p_h;
    std::int32_t j = high_word(z);
    const std::int32_t i = std::int32_t(low_word(z));
    if (j >= 0x40900000) { // z >= 1024
        if (((j - 0x40900000) | i) != 0) return s * inf; // s * huge * huge
        if (p_l + ovt > z - p_h) return s * inf;
    } else if ((j & 0x7fffffff) >= 0x4090cc00) { // z <= -1075
        if ((std::int32_t(std::uint32_t(j) - 0xc090cc00u) | i) != 0) return s * 0.0; // s * tiny * tiny
        if (p_l <= z - p_h) return s * 0.0;
    }
    // 2 ** (p_h + p_l)
    const std::int32_t ii = j & 0x7fffffff;
    int k = (ii >> 20) - 0x3ff;
    n = 0;
    if (ii > 0x3fe00000) { // |z| > 0.5: n = [z + 0.5]
        n = j + (0x00100000 >> (k + 1));
        k = ((n & 0x7fffffff) >> 20) - 0x3ff;
        const double t = with_words(std::uint32_t(n & ~(0x000fffff >> k)), 0);
        n = ((n & 0x000fffff) | 0x00100000) >> (20 - k);
        if (j < 0) n = -n;
        p_h -= t;
    }
    const double t = without_low(p_l + p_h);
    const double u = t * lg2_h;
    const double v = fmadd(lg2, p_l - (t - p_h), lg2_l * t);
    z = u + v;
    const double w = v - (z - u);
    const double tt = z * z;
    double p = fmadd(P5, tt, P4);
    p = fmadd(tt, p, P3);
    p = fmadd(tt, p, P2);
    p = fmadd(tt, p, P1);
    const double t1b = z - tt * p;
    const double r = (z * t1b) / (t1b - 2.0) - fmadd(z, w, w);
    z = 1.0 - (r - z);
    j = std::int32_t(std::uint32_t(high_word(z)) + std::uint32_t(n) * 0x100000u);
    if ((j >> 20) <= 0) z = std::ldexp(z, n); // a subnormal result (scalbn 800A2824)
    else z = with_high(z, std::uint32_t(j));
    return s * z;
}

} // namespace dw4::msl
