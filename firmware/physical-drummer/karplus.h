#ifndef PHYSICAL_KARPLUS_H
#define PHYSICAL_KARPLUS_H

#include "pd_math.h"

/* Karplus-Strong resonator, used for skins and woods (toms, congas,
   bongos, wood blocks, log drums). 2048 samples reaches ~47 Hz at 96 kHz. */
#define KARPLUS_MAX_DELAY 2048

typedef struct
{
    float delay[KARPLUS_MAX_DELAY];
    int delayLength;
    int writeIndex;
    float damping;      /* per-pass feedback gain */
    float brightness;   /* 0 = dark (heavy averaging) .. 1 = bright */
    float sampleRate;
    int active;
} KarplusResonator;

static void karplus_init(KarplusResonator *k, float sampleRate)
{
    /* the delay line is only ever read after a strike has filled it */
    k->sampleRate = sampleRate;
    k->delayLength = 100;
    k->writeIndex = 0;
    k->damping = 0.995f;
    k->brightness = 0.5f;
    k->active = 0;
}

static void karplus_set_frequency(KarplusResonator *k, float frequency)
{
    int length;
    if (frequency < 20.0f) frequency = 20.0f;
    length = (int)(k->sampleRate / frequency);
    if (length < 4) length = 4;
    if (length > KARPLUS_MAX_DELAY) length = KARPLUS_MAX_DELAY;
    k->delayLength = length;
}

static void karplus_set_damping(KarplusResonator *k, float damping)
{
    k->damping = pd_clampf(damping, 0.0f, 1.0f);
}

/* ring time as seconds to -60 dB, independent of pitch */
static void karplus_set_t60(KarplusResonator *k, float t60)
{
    double f = (double)k->sampleRate / (double)k->delayLength;
    if (t60 < 0.005f) t60 = 0.005f;
    k->damping = (float)pd_exp_d(-PD_LN1000 / ((double)t60 * f));
}

static void karplus_set_brightness(KarplusResonator *k, float brightness)
{
    k->brightness = pd_clampf(brightness, 0.0f, 1.0f);
}

/* Noise burst, low-passed by 'hardness' (soft mallet = dull burst),
   DC removed, normalised so the peak equals 'amplitude'. */
static void karplus_noise_strike(KarplusResonator *k, float amplitude, float hardness)
{
    int i, n = k->delayLength;
    float v = 0.0f, mean = 0.0f, peak = 0.0f;
    float a = 0.08f + 0.92f * pd_clampf(hardness, 0.0f, 1.0f);

    for (i = 0; i < n; i++)
    {
        v += a * (pd_noise() - v);
        k->delay[i] = v;
        mean += v;
    }
    mean /= (float)n;
    for (i = 0; i < n; i++)
    {
        k->delay[i] -= mean;
        if (pd_absf(k->delay[i]) > peak) peak = pd_absf(k->delay[i]);
    }
    if (peak < 1e-9f) peak = 1.0f;
    for (i = 0; i < n; i++) k->delay[i] *= amplitude / peak;
    k->writeIndex = 0;
    k->active = 1;
}

/* Deterministic half-sine pluck */
static void karplus_strike(KarplusResonator *k, float amplitude)
{
    int i, n = k->delayLength;
    for (i = 0; i < n; i++)
        k->delay[i] = (float)pd_sin_d(PD_PI * (double)i / (double)n) * amplitude;
    k->writeIndex = 0;
    k->active = 1;
}

static float karplus_process(KarplusResonator *k)
{
    int p1, p2;
    float a, b, avg, out;

    if (!k->active) return 0.0f;

    p1 = k->writeIndex;
    p2 = p1 + 1;
    if (p2 >= k->delayLength) p2 = 0;

    a = k->delay[p1];
    b = k->delay[p2];
    avg = (a + b) * 0.5f;
    avg = a * k->brightness + avg * (1.0f - k->brightness);
    avg *= k->damping;

    out = a;
    k->delay[p1] = avg;
    k->writeIndex = p2;
    return out;
}

static void karplus_clear(KarplusResonator *k)
{
    pd_zerof(k->delay, KARPLUS_MAX_DELAY);
    k->active = 0;
}

#endif
