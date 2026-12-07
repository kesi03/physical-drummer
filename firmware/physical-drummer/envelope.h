#ifndef PHYSICAL_ENVELOPE_H
#define PHYSICAL_ENVELOPE_H

#include "pd_math.h"

/* ADSR. Attack is linear. Decay and release are exponential and their
   times are T60 values (seconds to fall 60 dB), so a given number sounds
   the same at every sample rate. */

typedef enum { ENV_IDLE = 0, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN, ENV_RELEASE } EnvelopeState;

typedef struct
{
    float sampleRate;
    float attack, decay, sustain, release;
    float value;
    float attackInc, decayCoef, releaseCoef;
    EnvelopeState state;
} Envelope;

static void envelope_set_adsr(Envelope *e, float attack, float decay,
                              float sustain, float release)
{
    e->attack = attack;
    e->decay = decay;
    e->sustain = sustain;
    e->release = release;
    e->attackInc = (attack <= 0.00001f) ? 1.0f : 1.0f / (attack * e->sampleRate);
    e->decayCoef = pd_t60_coef(decay, e->sampleRate);
    e->releaseCoef = pd_t60_coef(release, e->sampleRate);
}

static void envelope_init(Envelope *e, float sampleRate)
{
    e->sampleRate = sampleRate;
    e->value = 0.0f;
    e->state = ENV_IDLE;
    envelope_set_adsr(e, 0.001f, 0.1f, 0.5f, 0.25f);
}

static void envelope_note_on(Envelope *e) { e->state = ENV_ATTACK; }

static void envelope_note_off(Envelope *e)
{
    if (e->state != ENV_IDLE) e->state = ENV_RELEASE;
}

/* damp a voice quickly (hi-hat choke, voice stealing) */
static void envelope_choke(Envelope *e, float seconds)
{
    e->release = seconds;
    e->releaseCoef = pd_t60_coef(seconds, e->sampleRate);
    envelope_note_off(e);
}

static float envelope_process(Envelope *e)
{
    switch (e->state)
    {
    case ENV_IDLE:
        return 0.0f;
    case ENV_ATTACK:
        e->value += e->attackInc;
        if (e->value >= 1.0f) { e->value = 1.0f; e->state = ENV_DECAY; }
        break;
    case ENV_DECAY:
        e->value = e->sustain + (e->value - e->sustain) * e->decayCoef;
        if (e->value - e->sustain < 0.001f)
        {
            if (e->sustain < 0.001f) { e->value = 0.0f; e->state = ENV_IDLE; }
            else { e->value = e->sustain; e->state = ENV_SUSTAIN; }
        }
        break;
    case ENV_SUSTAIN:
        break;
    case ENV_RELEASE:
        e->value *= e->releaseCoef;
        if (e->value < 0.001f) { e->value = 0.0f; e->state = ENV_IDLE; }
        break;
    }
    return e->value;
}

static int envelope_active(const Envelope *e) { return e->state != ENV_IDLE; }

#endif
