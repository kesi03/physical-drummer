/*
 * pd_math.h - freestanding math helpers for Physical Drummer.
 *
 * The Vibe FM target is freestanding WebAssembly: no libc, so no sinf,
 * expf, powf, rand, memset ... Everything the engine needs lives here.
 * Coefficient maths is done in double (only at note-on); per-sample maths
 * is float.
 */
#ifndef PD_MATH_H
#define PD_MATH_H

#include <stdint.h>

#define PD_PI     3.14159265358979323846
#define PD_TWO_PI 6.28318530717958647692
#define PD_LN2    0.69314718055994530942
#define PD_LN1000 6.90775527898213705205   /* -60 dB */

static inline float pd_absf(float x) { return x < 0.0f ? -x : x; }
static inline float pd_clampf(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

/* optnone: stops the compiler turning these loops into memset() calls,
   which do not exist in a freestanding build. */
__attribute__((noinline, optnone, unused))
static void pd_zero(void *p, int bytes)
{
    unsigned char *b = (unsigned char *)p;
    int i;
    for (i = 0; i < bytes; i++) b[i] = 0;
}

__attribute__((noinline, optnone, unused))
static void pd_zerof(float *p, int n)
{
    int i;
    for (i = 0; i < n; i++) p[i] = 0.0f;
}

/* ---- double precision, setup time only -------------------------------- */

static double pd_cos_d(double x)
{
    double x2, s = 1.0;
    if (x < 0.0) x = -x;
    x -= PD_TWO_PI * (double)(int)(x / PD_TWO_PI);
    if (x > PD_PI) x = PD_TWO_PI - x;
    if (x > PD_PI * 0.5) { x = PD_PI - x; s = -1.0; }
    x2 = x * x;
    return s * (1.0 - x2 * (1.0 / 2 - x2 * (1.0 / 24 - x2 * (1.0 / 720 -
           x2 * (1.0 / 40320 - x2 * (1.0 / 3628800 - x2 * (1.0 / 479001600)))))));
}

static double pd_sin_d(double x) { return pd_cos_d(x - PD_PI * 0.5); }

static double pd_exp_d(double x)
{
    int k = 0;
    double r;
    while (x > 0.5 || x < -0.5) { x *= 0.5; k++; }
    r = 1.0 + x * (1.0 + x / 2.0 * (1.0 + x / 3.0 * (1.0 + x / 4.0 *
        (1.0 + x / 5.0 * (1.0 + x / 6.0 * (1.0 + x / 7.0))))));
    while (k-- > 0) r *= r;
    return r;
}

static double pd_exp2_d(double x)
{
    int n = (int)x;
    double f, r;
    if (x < 0.0 && (double)n != x) n--;
    f = x - (double)n;
    r = pd_exp_d(f * PD_LN2);
    while (n > 0) { r *= 2.0; n--; }
    while (n < 0) { r *= 0.5; n++; }
    return r;
}

static double pd_sqrt_d(double x)
{
    double g;
    int k;
    if (x <= 0.0) return 0.0;
    g = (x > 1.0) ? x * 0.5 : 1.0;
    for (k = 0; k < 30; k++) g = 0.5 * (g + x / g);
    return g;
}

static float pd_mtof(float note)
{
    return (float)(440.0 * pd_exp2_d(((double)note - 69.0) / 12.0));
}

/* semitones -> frequency ratio */
static float pd_st2ratio(float st) { return (float)pd_exp2_d((double)st / 12.0); }

/* per-sample multiplier that reaches -60 dB after t60 seconds */
static float pd_t60_coef(float t60, float sr)
{
    if (t60 < 0.0001f) t60 = 0.0001f;
    return (float)pd_exp_d(-PD_LN1000 / ((double)t60 * (double)sr));
}

/* one-pole lowpass coefficient for cutoff fc (Hz) */
static float pd_lp_coef(float fc, float sr)
{
    if (fc > sr * 0.45f) fc = sr * 0.45f;
    if (fc < 1.0f) fc = 1.0f;
    return (float)(1.0 - pd_exp_d(-PD_TWO_PI * (double)fc / (double)sr));
}

/* ---- per-sample, float ------------------------------------------------- */

/* sine of a phase in turns [0,1): parabola + correction, ~0.1 % error */
static inline float pd_fsin(float p)
{
    float s = 1.0f, y;
    if (p >= 0.5f) { p -= 0.5f; s = -1.0f; }
    y = 16.0f * p * (0.5f - p);
    y = y + 0.225f * (y * y - y);
    return s * y;
}

static inline float pd_tanh(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

static uint32_t pd_rng_state = 22222u;

static inline float pd_noise(void)
{
    uint32_t x = pd_rng_state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    pd_rng_state = x;
    return (float)((int32_t)x) * (1.0f / 2147483648.0f);
}

#endif
