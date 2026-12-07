#ifndef PHYSICAL_BODY_MODELS_H
#define PHYSICAL_BODY_MODELS_H

#include "pd_math.h"

/* Body / shell colouration: three parallel two-pole band-pass resonators
   (unity peak gain), mixed with the dry signal. */

typedef enum { BODY_NONE = 0, BODY_WOOD, BODY_METAL, BODY_TUBE, BODY_BOX, BODY_DRUMSHELL, BODY_CUSTOM } BodyType;

typedef struct { float g, c1, c2, y1, y2; } SimpleResonator;

typedef struct
{
    BodyType type;
    float sampleRate;
    float amount;       /* 0..1 dry/wet */
    float q;            /* 0..1 -> Q 2..30 */
    float freq[3];
    SimpleResonator r[3];
} BodyModel;

static void body_update(BodyModel *b)
{
    int i;
    double Q = 2.0 + 28.0 * (double)b->q;
    for (i = 0; i < 3; i++)
    {
        double f = (double)b->freq[i];
        double w = PD_TWO_PI * f / (double)b->sampleRate;
        double r = pd_exp_d(-PD_PI * (f / Q) / (double)b->sampleRate);
        double d = 1.0 - 2.0 * r * pd_cos_d(2.0 * w) + r * r;
        double g = pd_sqrt_d(d);   /* |1 - r e^{-2jw}| : makes the peak gain 1 */
        b->r[i].c1 = (float)(2.0 * r * pd_cos_d(w));
        b->r[i].c2 = (float)(-r * r);
        b->r[i].g = (float)((1.0 - r) * g);
    }
}

static void body_set_type(BodyModel *b, BodyType type)
{
    static const float F[7][3] =
    {
        {    0,    0,    0 },   /* none      */
        {  200,  450,  900 },   /* wood      */
        {  700, 1600, 3200 },   /* metal     */
        {  110,  220,  440 },   /* tube      */
        {   80,  180,  300 },   /* box       */
        {  120,  260,  500 },   /* drum shell*/
        {    0,    0,    0 },   /* custom: set by body_set_custom() */
    };
    int i;
    b->type = type;
    if (type != BODY_CUSTOM) for (i = 0; i < 3; i++) b->freq[i] = F[type][i];
    if (type != BODY_NONE && type != BODY_CUSTOM) body_update(b);
}

static void body_init(BodyModel *b, float sampleRate)
{
    int i;
    b->sampleRate = sampleRate;
    b->amount = 0.5f;
    b->q = 0.5f;
    for (i = 0; i < 3; i++) b->r[i].y1 = b->r[i].y2 = 0.0f;
    body_set_type(b, BODY_NONE);
}

/* shell resonance at 'hz' with two upper resonances (geometry model) */
static void body_set_custom(BodyModel *b, float hz)
{
    hz = pd_clampf(hz, 40.0f, b->sampleRate * 0.2f);
    b->type = BODY_CUSTOM;
    b->freq[0] = hz;
    b->freq[1] = hz * 2.17f;
    b->freq[2] = hz * 4.1f;
    body_update(b);
}

static void body_set_amount(BodyModel *b, float amount) { b->amount = pd_clampf(amount, 0.0f, 1.0f); }

static void body_set_q(BodyModel *b, float q)
{
    b->q = pd_clampf(q, 0.0f, 1.0f);
    if (b->type != BODY_NONE) body_update(b);
}

static float body_process(BodyModel *b, float in)
{
    int i;
    float wet = 0.0f;
    if (b->type == BODY_NONE) return in;
    for (i = 0; i < 3; i++)
    {
        SimpleResonator *r = &b->r[i];
        float y = r->g * in + r->c1 * r->y1 + r->c2 * r->y2;
        if (y < 1e-18f && y > -1e-18f) y = 0.0f;
        r->y2 = r->y1;
        r->y1 = y;
        wet += y;
    }
    return in * (1.0f - 0.4f * b->amount) + wet * b->amount;
}

#endif
