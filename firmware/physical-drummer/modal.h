#ifndef PHYSICAL_MODAL_H
#define PHYSICAL_MODAL_H

#include "pd_math.h"

/* Modal resonator: a bank of decaying sinusoids, each one a two-pole
   resonator  y[n] = 2 r cos(w) y[n-1] - r^2 y[n-2].  No sin() per sample and
   the decay is part of the filter. Decay is given as T60 seconds. */

#define MODAL_MAX_MODES 16

typedef struct
{
    float c1, r2;       /* recursion coefficients      */
    float s1, s2;       /* state                       */
    float amp;          /* amplitude when struck       */
    float r, sinw;      /* kept for the strike         */
    int active;
} ModalMode;

typedef struct
{
    ModalMode modes[MODAL_MAX_MODES];
    int modeCount;
    float sampleRate;
} ModalResonator;

static void modal_init(ModalResonator *m, float sampleRate)
{
    int i;
    m->sampleRate = sampleRate;
    m->modeCount = 0;
    for (i = 0; i < MODAL_MAX_MODES; i++) { m->modes[i].active = 0; m->modes[i].s1 = m->modes[i].s2 = 0.0f; }
}

static void modal_clear(ModalResonator *m)
{
    int i;
    for (i = 0; i < MODAL_MAX_MODES; i++) { m->modes[i].active = 0; m->modes[i].s1 = m->modes[i].s2 = 0.0f; }
    m->modeCount = 0;
}

static void modal_set_mode(ModalResonator *m, int index, float frequency,
                           float amplitude, float t60)
{
    ModalMode *md;
    double w, r;

    if (index < 0 || index >= MODAL_MAX_MODES) return;
    md = &m->modes[index];
    if (index >= m->modeCount) m->modeCount = index + 1;

    if (frequency >= 0.45f * m->sampleRate || frequency < 1.0f)
    {
        md->active = 0;     /* above Nyquist: silently skipped */
        return;
    }

    w = PD_TWO_PI * (double)frequency / (double)m->sampleRate;
    r = (double)pd_t60_coef(t60, m->sampleRate);
    md->c1 = (float)(2.0 * r * pd_cos_d(w));
    md->r2 = (float)(r * r);
    md->r = (float)r;
    md->sinw = (float)pd_sin_d(w);
    md->amp = amplitude;
    md->s1 = md->s2 = 0.0f;
    md->active = 1;
}

/* start every mode as  amp * velocity * r^n * sin(w n) */
static void modal_strike(ModalResonator *m, float velocity)
{
    int i;
    for (i = 0; i < m->modeCount; i++)
    {
        ModalMode *md = &m->modes[i];
        if (!md->active) continue;
        md->s1 = md->amp * velocity * md->r * md->sinw;
        md->s2 = 0.0f;
    }
}

static float modal_process(ModalResonator *m)
{
    int i;
    float sum = 0.0f;
    for (i = 0; i < m->modeCount; i++)
    {
        ModalMode *md = &m->modes[i];
        float next;
        if (!md->active) continue;
        sum += md->s1;
        next = md->c1 * md->s1 - md->r2 * md->s2;
        if (next < 1e-18f && next > -1e-18f && md->s1 < 1e-18f && md->s1 > -1e-18f) next = 0.0f;
        md->s2 = md->s1;
        md->s1 = next;
    }
    return sum;
}

/* ---- presets ----------------------------------------------------------- */

typedef enum
{
    MP_STEEL = 0, MP_HANDPAN, MP_TONGUE, MP_MARIMBA, MP_VIBRAPHONE,
    MP_GLOCKENSPIEL, MP_TUBULAR, MP_COWBELL, MP_TRIANGLE, MP_AGOGO,
    MP_WOOD, MP_LOG, MP_SHELL, MP_GONG, MP_XYLOPHONE,
    MP_COUNT
} ModalPresetId;

typedef struct { int n; float ratio[6]; float amp[6]; float t60[6]; } ModalPreset;

static const ModalPreset MODAL_PRESETS[MP_COUNT] =
{
    /* steel drum   */ { 5, {1, 2, 3, 4.25f, 5.4f, 0},   {1, .6f, .3f, .25f, .15f, 0}, {2.6f, 1.8f, 1.2f, .9f, .6f, 0} },
    /* handpan      */ { 4, {1, 2, 3, 4, 0, 0},          {1, .6f, .25f, .12f, 0, 0},    {4.0f, 3.0f, 2.2f, 1.5f, 0, 0} },
    /* tongue drum  */ { 4, {1, 2.02f, 3.1f, 4.2f, 0, 0},{1, .4f, .2f, .1f, 0, 0},      {1.6f, .9f, .5f, .3f, 0, 0} },
    /* marimba      */ { 3, {1, 4, 9.9f, 0, 0, 0},       {1, .5f, .2f, 0, 0, 0},        {1.2f, .35f, .12f, 0, 0, 0} },
    /* vibraphone   */ { 3, {1, 4, 10, 0, 0, 0},         {1, .35f, .12f, 0, 0, 0},      {5.0f, 2.0f, .8f, 0, 0, 0} },
    /* glockenspiel */ { 4, {1, 2.76f, 5.4f, 8.93f, 0, 0},{1, .8f, .6f, .3f, 0, 0},     {3.0f, 1.5f, .8f, .4f, 0, 0} },
    /* tubular bell */ { 5, {1, 2.76f, 5.4f, 8.93f, 13.3f, 0},{1, .8f, .5f, .2f, .1f, 0},{8.0f, 6.0f, 4.0f, 2.5f, 1.5f, 0} },
    /* cowbell      */ { 3, {1, 1.51f, 2.4f, 0, 0, 0},   {1, .8f, .3f, 0, 0, 0},        {.6f, .35f, .15f, 0, 0, 0} },
    /* triangle     */ { 4, {1, 2.57f, 4.1f, 5.7f, 0, 0},{1, .6f, .5f, .3f, 0, 0},       {2.5f, 2.0f, 1.4f, 1.0f, 0, 0} },
    /* agogo        */ { 3, {1, 2.6f, 4.8f, 0, 0, 0},    {1, .5f, .25f, 0, 0, 0},        {.6f, .4f, .2f, 0, 0, 0} },
    /* wood block   */ { 3, {1, 2.4f, 3.9f, 0, 0, 0},    {1, .5f, .25f, 0, 0, 0},        {.14f, .08f, .05f, 0, 0, 0} },
    /* log / slit   */ { 3, {1, 2.76f, 5.4f, 0, 0, 0},   {1, .45f, .18f, 0, 0, 0},       {.55f, .22f, .08f, 0, 0, 0} },
    /* timbale shell*/ { 3, {1, 1.52f, 2.31f, 0, 0, 0},  {1, .6f, .4f, 0, 0, 0},         {.12f, .08f, .05f, 0, 0, 0} },
    /* gong         */ { 6, {1, 1.45f, 2.02f, 2.79f, 3.66f, 4.81f}, {1, .75f, .55f, .4f, .28f, .18f}, {6, 5, 4, 3, 2, 1.2f} },
    /* xylophone    */ { 3, {1, 3, 6, 0, 0, 0},          {1, .55f, .3f, 0, 0, 0},       {1.4f, .5f, .25f, 0, 0, 0} },
};

/* decayScale multiplies every T60; upperGain scales partials above the
   fundamental (brightness / hardness / metallic all end up here). */
static void modal_make_preset(ModalResonator *m, int id, float f,
                              float decayScale, float upperGain)
{
    const ModalPreset *p = &MODAL_PRESETS[id];
    int i;
    modal_clear(m);
    for (i = 0; i < p->n; i++)
        modal_set_mode(m, i, f * p->ratio[i],
                       p->amp[i] * (i ? upperGain : 1.0f),
                       p->t60[i] * decayScale);
}

#endif
