#ifndef PHYSICAL_REVERB_H
#define PHYSICAL_REVERB_H

#include "pd_math.h"

/* Small stereo Schroeder/Freeverb-style room: 4 damped combs + 2 allpasses
   per side, static memory. Lengths are scaled from 44.1 kHz and clamped, so
   it works up to ~96 kHz. */
#define RV_MAXC 3300
#define RV_MAXA 1300

typedef struct
{
    float cl[4][RV_MAXC], cr[4][RV_MAXC];
    float al[2][RV_MAXA], ar[2][RV_MAXA];
    int lenC[4], lenCR[4], posC[4], posCR[4];
    int lenA[2], lenAR[2], posA[2], posAR[2];
    float lpL[4], lpR[4];
    float fb, damp;
} PDReverb;

static int rv_len(int base, float sr, int max)
{
    int n = (int)((float)base * sr / 44100.0f);
    if (n < 8) n = 8;
    if (n > max) n = max;
    return n;
}

static void reverb_init(PDReverb *rv, float sr)
{
    static const int C[4] = { 1116, 1188, 1277, 1356 };
    static const int A[2] = { 556, 441 };
    int i;
    for (i = 0; i < 4; i++)
    {
        pd_zerof(rv->cl[i], RV_MAXC);
        pd_zerof(rv->cr[i], RV_MAXC);
        rv->lenC[i]  = rv_len(C[i], sr, RV_MAXC);
        rv->lenCR[i] = rv_len(C[i] + 23, sr, RV_MAXC);
        rv->posC[i] = rv->posCR[i] = 0;
        rv->lpL[i] = rv->lpR[i] = 0.0f;
    }
    for (i = 0; i < 2; i++)
    {
        pd_zerof(rv->al[i], RV_MAXA);
        pd_zerof(rv->ar[i], RV_MAXA);
        rv->lenA[i]  = rv_len(A[i], sr, RV_MAXA);
        rv->lenAR[i] = rv_len(A[i] + 23, sr, RV_MAXA);
        rv->posA[i] = rv->posAR[i] = 0;
    }
    rv->fb = 0.8f;
    rv->damp = 0.3f;
}

/* space 0..1 = room size. Feedback stays moderate: at very high
   feedback the combs ring at their own spacings and colour sustained
   pitched tones (a handpan note can lose its fundamental to the
   octave partial, or sound pulled toward a comb resonance). */
static void reverb_set_space(PDReverb *rv, float space)
{
    rv->fb = 0.55f + 0.25f * pd_clampf(space, 0.0f, 1.0f);
}

static void reverb_process(PDReverb *rv, float in, float *outL, float *outR)
{
    int i;
    float sl = 0.0f, sr_ = 0.0f, x = in * 0.25f;

    for (i = 0; i < 4; i++)
    {
        float y = rv->cl[i][rv->posC[i]];
        rv->lpL[i] = y * (1.0f - rv->damp) + rv->lpL[i] * rv->damp;
        if (rv->lpL[i] < 1e-18f && rv->lpL[i] > -1e-18f) rv->lpL[i] = 0.0f;
        rv->cl[i][rv->posC[i]] = x + rv->lpL[i] * rv->fb;
        if (++rv->posC[i] >= rv->lenC[i]) rv->posC[i] = 0;
        sl += y;

        y = rv->cr[i][rv->posCR[i]];
        rv->lpR[i] = y * (1.0f - rv->damp) + rv->lpR[i] * rv->damp;
        if (rv->lpR[i] < 1e-18f && rv->lpR[i] > -1e-18f) rv->lpR[i] = 0.0f;
        rv->cr[i][rv->posCR[i]] = x + rv->lpR[i] * rv->fb;
        if (++rv->posCR[i] >= rv->lenCR[i]) rv->posCR[i] = 0;
        sr_ += y;
    }
    for (i = 0; i < 2; i++)
    {
        float b = rv->al[i][rv->posA[i]];
        rv->al[i][rv->posA[i]] = sl + b * 0.5f;
        if (++rv->posA[i] >= rv->lenA[i]) rv->posA[i] = 0;
        sl = b - sl;

        b = rv->ar[i][rv->posAR[i]];
        rv->ar[i][rv->posAR[i]] = sr_ + b * 0.5f;
        if (++rv->posAR[i] >= rv->lenAR[i]) rv->posAR[i] = 0;
        sr_ = b - sr_;
    }
    *outL = sl;
    *outR = sr_;
}

#endif
