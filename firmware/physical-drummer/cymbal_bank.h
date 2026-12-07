#ifndef PHYSICAL_CYMBAL_BANK_H
#define PHYSICAL_CYMBAL_BANK_H

#include "modal.h"

/* Cymbals and hats.
 *
 * The classic way to get a real metallic cymbal out of a synth: a cluster of
 * inharmonic square oscillators (the 808 set, plus a second set a ratio
 * above for the big cymbals). Their upper harmonics interleave into
 * hundreds of non-harmonic partials. That cluster is high-passed into two
 * bands, MID and HI, each with its own decay (the highs die first, which is
 * what makes it sound like brass rather than hiss), with a little noise and a
 * stick transient on top. The ride adds three ringing "ping" partials.
 */
#define CYMBAL_OSC 12

typedef enum
{
    CYMBAL_HIHAT_CLOSED, CYMBAL_HIHAT_OPEN, CYMBAL_CRASH,
    CYMBAL_RIDE, CYMBAL_SPLASH, CYMBAL_CHINA
} CymbalType;

typedef struct
{
    float fMul;                       /* scales the oscillator set            */
    float hpMid, hpHi;                /* band corner frequencies (Hz)         */
    float midT60, hiT60;              /* decay of each band (s)               */
    float midLevel, hiLevel, noiseLevel;
    float tickT60, tickLevel;
    int osc, ping, detune;
    float pingLevel;
} CymSpec;

static const CymSpec CYM_SPECS[6] =
{
    /* closed  */ { 1.00f, 5000, 8000, 0.06f, 0.05f, 0.5f, 1.0f, 0.25f, 0.006f, 0.6f,  6, 0, 0, 0.00f },
    /* open    */ { 1.00f, 4500, 7500, 0.90f, 0.60f, 0.6f, 1.0f, 0.25f, 0.008f, 0.6f,  6, 0, 0, 0.00f },
    /* crash   */ { 1.20f, 2500, 6000, 2.60f, 1.80f, 1.0f, 0.8f, 0.30f, 0.020f, 0.7f, 12, 0, 0, 0.00f },
    /* ride    */ { 1.00f, 3500, 7000, 3.20f, 1.30f, 0.6f, 0.4f, 0.15f, 0.005f, 0.5f, 12, 1, 0, 0.12f },
    /* splash  */ { 1.60f, 3500, 7500, 1.10f, 0.70f, 0.8f, 1.0f, 0.30f, 0.010f, 0.7f, 12, 0, 0, 0.00f },
    /* china   */ { 0.80f, 2000, 5500, 1.90f, 1.20f, 1.0f, 1.0f, 0.40f, 0.015f, 0.8f, 12, 0, 1, 0.00f },
};

/* the 808 square-wave set, then the same set x1.36 */
static const float CYM_OSC_HZ[CYMBAL_OSC] =
{
    263.0f, 400.0f, 421.0f, 474.0f, 587.0f, 845.0f,
    358.0f, 545.0f, 573.0f, 645.0f, 798.0f, 1150.0f
};

typedef struct
{
    float phase[CYMBAL_OSC], inc[CYMBAL_OSC];
    int count;
    float sampleRate;
    float sqGain, noiseGain;
    float am, ah;                          /* high-pass corner coefficients    */
    float m1, m2, h1, h2;                  /* high-pass states                 */
    float midEnv, midCoef, midGain;
    float hiEnv, hiCoef, hiGain;
    float tickEnv, tickCoef, tickGain;
    float pPhase[3], pInc[3], pAmp[3], pCoef, pLevel;
    float lo, aLo;                         /* gentle top roll-off              */
    int active;
} CymbalBank;

static float cymbal_t60(int type) { return CYM_SPECS[type].midT60; }

static void cymbal_init(CymbalBank *c, float sampleRate)
{
    int i;
    c->sampleRate = sampleRate;
    c->count = 0;
    c->active = 0;
    c->sqGain = c->noiseGain = 0.0f;
    c->am = c->ah = 0.0f;
    c->m1 = c->m2 = c->h1 = c->h2 = 0.0f;
    c->midEnv = c->hiEnv = c->tickEnv = 0.0f;
    c->midCoef = c->hiCoef = c->tickCoef = 0.0f;
    c->midGain = c->hiGain = c->tickGain = 0.0f;
    c->pCoef = c->pLevel = 0.0f;
    c->lo = c->aLo = 0.0f;
    for (i = 0; i < CYMBAL_OSC; i++) c->phase[i] = c->inc[i] = 0.0f;
    for (i = 0; i < 3; i++) c->pPhase[i] = c->pInc[i] = c->pAmp[i] = 0.0f;
}

/* Configure from any CymSpec. Cymbals use their factory profile; the
   geometry model copies a profile and overrides the physical fields. */
static void cymbal_configure_full(CymbalBank *c, const CymSpec *s, float decayScale,
                                  float brightness, float metallic)
{
    static const float PING_HZ[3] = { 2350.0f, 3480.0f, 4720.0f };
    float sr = c->sampleRate;
    int i;

    c->count = s->osc;
    for (i = 0; i < s->osc; i++)
    {
        float f = CYM_OSC_HZ[i] * s->fMul;
        if (s->detune) f *= (i & 1) ? 1.13f : 0.92f;
        c->inc[i] = f / sr;
        c->phase[i] = (float)((i * 381966) % 1000) * 0.001f;
    }
    /* oscillators carry the metal, noise the air; Metallic trades them */
    c->sqGain = (0.5f + 1.0f * metallic) * 0.9f / (float)pd_sqrt_d((double)s->osc);
    c->noiseGain = s->noiseLevel * (1.4f - 0.8f * metallic);

    c->am = pd_lp_coef(s->hpMid * (0.6f + 0.8f * brightness), sr);
    c->ah = pd_lp_coef(s->hpHi * (0.6f + 0.8f * brightness), sr);
    c->midCoef = pd_t60_coef(s->midT60 * decayScale, sr);
    c->hiCoef = pd_t60_coef(s->hiT60 * decayScale, sr);
    c->tickCoef = pd_t60_coef(s->tickT60, sr);
    c->midGain = s->midLevel * (1.5f - brightness);
    c->hiGain = s->hiLevel * (0.5f + brightness);
    c->tickGain = s->tickLevel;
    c->aLo = pd_lp_coef(11000.0f, sr);
    c->lo = 0.0f;

    c->pLevel = s->ping ? s->pingLevel : 0.0f;
    c->pCoef = pd_t60_coef(2.5f * decayScale, sr);
    for (i = 0; i < 3; i++) { c->pInc[i] = PING_HZ[i] / sr; c->pPhase[i] = 0.0f; }
}

static void cymbal_configure(CymbalBank *c, int type, float decayScale,
                             float brightness, float metallic)
{
    cymbal_configure_full(c, &CYM_SPECS[type], decayScale, brightness, metallic);
}

static void cymbal_strike(CymbalBank *c, float velocity, int type)
{
    int i;
    (void)type;
    c->midEnv = velocity;
    c->hiEnv = velocity;
    c->tickEnv = velocity;
    c->m1 = c->m2 = c->h1 = c->h2 = 0.0f;
    for (i = 0; i < 3; i++) c->pAmp[i] = velocity * (1.0f - 0.25f * (float)i);
    c->active = 1;
}

static void cymbal_stop(CymbalBank *c) { c->active = 0; }

static float cymbal_process(CymbalBank *c)
{
    int i;
    float sq = 0.0f, x, y1, y2, hy, mid, out, ping = 0.0f;

    if (!c->active) return 0.0f;

    for (i = 0; i < c->count; i++)
    {
        c->phase[i] += c->inc[i];
        if (c->phase[i] >= 1.0f) c->phase[i] -= 1.0f;
        sq += (c->phase[i] < 0.5f) ? 1.0f : -1.0f;
    }
    x = sq * c->sqGain + pd_noise() * c->noiseGain;

    /* two cascaded one-pole high-passes at the mid corner */
    c->m1 += c->am * (x - c->m1);
    y1 = x - c->m1;
    c->m2 += c->am * (y1 - c->m2);
    y2 = y1 - c->m2;
    /* and at the hi corner */
    c->h1 += c->ah * (x - c->h1);
    y1 = x - c->h1;
    c->h2 += c->ah * (y1 - c->h2);
    hy = y1 - c->h2;

    mid = y2 - hy;                       /* between the two corners */
    c->midEnv *= c->midCoef;
    c->hiEnv *= c->hiCoef;
    c->tickEnv *= c->tickCoef;
    out = mid * c->midEnv * c->midGain + hy * (c->hiEnv * c->hiGain + c->tickEnv * c->tickGain);

    if (c->pLevel > 0.0f)
        for (i = 0; i < 3; i++)
        {
            c->pPhase[i] += c->pInc[i];
            if (c->pPhase[i] >= 1.0f) c->pPhase[i] -= 1.0f;
            ping += pd_fsin(c->pPhase[i]) * c->pAmp[i];
            c->pAmp[i] *= c->pCoef;
        }
    out = (out + ping * c->pLevel) * 4.5f;
    c->lo += c->aLo * (out - c->lo);
    return c->lo;
}

#endif
