#ifndef PHYSICAL_PRESETS_H
#define PHYSICAL_PRESETS_H

#include "physical_drummer.h"
#include "pd_math.h"

/* Program names, pad maps, root notes and default control sets. */

static const char *const PD_PROGRAM_NAMES[PD_PRESET_COUNT] =
{
    "Rock Kit", "Jazz Kit", "Brush Kit", "Latin", "Wood Perc", "Metal Perc",
    "Salsa", "Orchestral", "Steel Drum", "Handpan", "Tongue Drum", "Marimba", "Vibraphone",
    "Tubular Bells", "Glockenspiel", "Xylophone", "Folk"
};

static int pd_is_pad_preset(int p)
{
    return (p >= PD_ROCK_KIT && p <= PD_ORCHESTRAL) || p == PD_FOLK;
}
static int pd_is_keyboard_preset(int p) { return !pd_is_pad_preset(p); }

/* Incoming MIDI follows General MIDI percussion (notes 35..81) in every pad program.
   The 16-pad layout of the current program (what the device pads and the Editor grid play)
   is also reachable from MIDI on notes 84..99, which is clear of the GM drum range. */
#define PD_PAD_NOTE_BASE 84

static int pd_pad_note(int preset, int pad)
{
    (void)preset;
    return PD_PAD_NOTE_BASE + (pad & 15);
}

static int pd_root_note(int preset)
{
    switch (preset)
    {
    case PD_HANDPAN:      return 50;
    case PD_TONGUE_DRUM:  return 48;
    case PD_MARIMBA:      return 48;
    case PD_GLOCKENSPIEL: return 72;
    case PD_XYLOPHONE:    return 60;
    default:              return 60;
    }
}

/* brightness decay hardness body body_q metallic humanize reverb space width tune transpose */
static const float PD_DEFAULTS[PD_PRESET_COUNT][12] =
{
    /* rock   */ { .60f, .40f, .70f, .80f, .40f, .40f, .20f, .15f, .50f, .50f, 0, 0 },
    /* jazz   */ { .40f, .70f, .35f, .90f, .30f, .20f, .50f, .25f, .50f, .60f, 0, 0 },
    /* brush  */ { .30f, .50f, .20f, .80f, .30f, .20f, .50f, .25f, .50f, .60f, 0, 0 },
    /* latin  */ { .80f, .50f, .90f, .70f, .60f, .30f, .40f, .10f, .40f, .70f, 0, 0 },
    /* wood   */ { .70f, .40f, .80f, .70f, .50f, .10f, .30f, .15f, .40f, .60f, 0, 0 },
    /* metal  */ { .80f, .60f, .70f, .50f, .60f, .90f, .20f, .20f, .50f, .70f, 0, 0 },
    /* salsa  */ { .75f, .55f, .80f, .70f, .55f, .40f, .35f, .12f, .40f, .70f, 0, 0 },
    /* orch   */ { .55f, .80f, .60f, .85f, .55f, .55f, .10f, .45f, .80f, .80f, 0, 0 },
    /* steel  */ { .90f, .90f, .60f, .75f, .80f, 1.0f, .10f, .30f, .60f, .90f, 0, 0 },
    /* hpan   */ { .50f, .90f, .40f, .60f, .60f, .60f, .10f, .30f, .60f, .90f, 0, 0 },
    /* tongue */ { .50f, .60f, .40f, .70f, .50f, .30f, .10f, .25f, .50f, .80f, 0, 0 },
    /* marimba*/ { .50f, .50f, .50f, .90f, .60f, .10f, .10f, .20f, .50f, .80f, 0, 0 },
    /* vibes  */ { .60f, 1.0f, .40f, .90f, .70f, .80f, .00f, .35f, .60f, 1.0f, 0, 0 },
    /* tubular*/ { .60f, 1.0f, .50f, .70f, .70f, .90f, .00f, .40f, .70f, 1.0f, 0, 0 },
    /* glock  */ { .80f, .60f, .60f, .30f, .50f, .90f, .00f, .30f, .60f, .90f, 0, 0 },
    /* xylo   */ { .85f, .35f, .75f, .60f, .60f, .15f, .05f, .30f, .55f, .85f, 0, 0 },
    /* folk   */ { .55f, .50f, .65f, .85f, .45f, .25f, .30f, .18f, .45f, .65f, 0, 0 },
};

static void pd_load_preset(int preset, physical_drummer_ctrl *c)
{
    const float *d;
    if (preset < 0 || preset >= PD_PRESET_COUNT) preset = PD_ROCK_KIT;
    d = PD_DEFAULTS[preset];
    c->brightness = d[0]; c->decay = d[1]; c->hardness = d[2]; c->body = d[3];
    c->body_q = d[4]; c->metallic = d[5]; c->humanize = d[6]; c->reverb = d[7];
    c->space = d[8]; c->width = d[9]; c->tune = d[10]; c->transpose = d[11];
}

#endif
