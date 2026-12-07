/*
 * physical_drummer_impl.h - the Physical Drummer engine.
 *
 *   note -> instrument  ->  exciter -> Karplus / Modal / Cymbal -> body
 *        -> envelope -> pan -> mix -> room reverb
 *
 * Everything here runs in the audio flow only.
 */
#ifndef PHYSICAL_DRUMMER_IMPL_H
#define PHYSICAL_DRUMMER_IMPL_H

#include "pd_math.h"
#include "envelope.h"
#include "karplus.h"
#include "modal.h"
#include "body_models.h"
#include "cymbal_bank.h"
#include "pd_geometry.h"
#include "reverb.h"
#include "physical_drummer.h"
#include "presets.h"

/* ---- instruments ------------------------------------------------------- */

typedef enum
{
    K_NONE = 0, K_KICK, K_SNARE, K_CLAP, K_HAT_C, K_HAT_O, K_CYM,
    K_SKIN, K_WOOD, K_METAL, K_SHAKER, K_BAR, K_MEMB,
    K_GUIRO, K_WHISTLE, K_CUICA, K_GEOM, K_GEOM_CYM
} PDKind;

/* meaning of freq / p1 / p2 depends on the kind:
   KICK   base Hz, sweep amount, T60          SNARE  tone Hz, -, T60
   GUIRO  Hz, ticks, tick period (s)   WHISTLE Hz, length (s), -   CUICA Hz, length (s), 0 open / 1 mute
   GEOM   geometry drum: everything comes from the PDGeometry the slot points to
   GEOM_CYM physical cymbal: everything comes from the PDCymGeometry the slot points to
   CLAP   -, -, -                             HAT/CYM  -, cymbal type, -
   SKIN   Hz, T60, brightness   MEMB   Hz, T60, variant (0 conga, 1 slap, 2 mute, 3 bongo, 4 tom, 5-7 cajon bass/slap/tap, 8 timbale, 9 timbale rim, 10 timpani, 11 frame drum)
                   WOOD   Hz, T60, brightness
   METAL  Hz, modal preset, -                 SHAKER centre Hz, T60, level   */
typedef struct
{
    uint8_t kind;
    float freq, p1, p2, pan, gain;
    const PDGeometry *geo;           /* K_GEOM                                  */
    const PDCymGeometry *cymg;       /* K_GEOM_CYM                              */
    float ens;                       /* ensemble amount 0..1 (0 = one player)   */
} PDInstr;   /* gain 0 = 1.0 */

#define I(k, f, a, b, p) { k, f, a, b, p, 1.0f, 0, 0, 0 }

static const PDInstr KIT_ROCK[16] =
{
    I(K_KICK, 52, 2.2f, .45f, 0),      I(K_SNARE, 190, 0, .30f, .05f),
    I(K_HAT_C, 0, 0, 0, .35f),         I(K_HAT_O, 0, 0, 0, .35f),
    I(K_MEMB, 210, .50f, 4, -.25f),    I(K_MEMB, 160, .55f, 4, -.05f),
    I(K_MEMB, 110, .65f, 4, .30f),  I(K_CYM, 0, CYMBAL_CRASH, 0, -.55f),
    I(K_CYM, 0, CYMBAL_RIDE, 0, .5f),  I(K_METAL, 540, MP_COWBELL, 0, .15f),
    I(K_CLAP, 0, 0, 0, 0),             I(K_WOOD, 900, .06f, .5f, -.1f),
    I(K_CYM, 0, CYMBAL_SPLASH, 0, -.35f), I(K_CYM, 0, CYMBAL_CHINA, 0, .6f),
    I(K_MEMB, 440, .26f, 3, -.4f),     I(K_MEMB, 150, .75f, 0, .4f),
};

static const PDInstr KIT_LATIN[16] =
{
    I(K_MEMB, 125, .85f, 0, -.3f),     I(K_MEMB, 160, .75f, 0, -.1f),
    I(K_MEMB, 205, .65f, 0, .15f),     I(K_MEMB, 160, .30f, 1, .30f),
    I(K_MEMB, 340, .28f, 3, -.45f),    I(K_MEMB, 450, .24f, 3, -.30f),
    I(K_METAL, 800, MP_COWBELL, 0, .35f), I(K_METAL, 540, MP_COWBELL, 0, .45f),
    I(K_WOOD, 1000, .10f, .12f, -.2f), I(K_WOOD, 750, .12f, .12f, -.1f),
    I(K_WOOD, 2400, .07f, .15f, 0),    I(K_METAL, 2800, MP_TRIANGLE, 0, .5f),
    I(K_METAL, 900, MP_AGOGO, 0, .3f), I(K_METAL, 680, MP_AGOGO, 0, .4f),
    I(K_SHAKER, 6500, .18f, 1.0f, .55f), I(K_SHAKER, 4500, .30f, .8f, -.55f),
};

static const PDInstr KIT_WOOD[16] =
{
    I(K_WOOD, 1100, .10f, .12f, -.3f), I(K_WOOD, 800, .12f, .12f, -.15f),
    I(K_WOOD, 2400, .07f, .15f, 0),    I(K_MEMB, 90, .26f, 5, -.1f),    /* cajon bass */
    I(K_MEMB, 330, .16f, 6, .15f),     I(K_MEMB, 200, .12f, 7, .3f),    /* cajon slap, tap */
    I(K_METAL, 260, MP_LOG, 0, -.4f),  I(K_METAL, 190, MP_LOG, 0, -.5f),/* slit (log) drum */
    I(K_SHAKER, 5000, .25f, .6f, .4f), I(K_SHAKER, 7000, .15f, .8f, .5f),
    I(K_WOOD, 1700, .05f, .25f, -.2f), I(K_WOOD, 1300, .08f, .30f, .2f),
    I(K_METAL, 600, MP_WOOD, 0, -.1f), I(K_METAL, 450, MP_WOOD, 0, 0),
    I(K_METAL, 330, MP_WOOD, 0, .1f),  I(K_WOOD, 1500, .09f, .12f, .35f),
};

static const PDInstr KIT_METAL[16] =
{
    I(K_METAL, 800, MP_COWBELL, 0, .3f), I(K_METAL, 540, MP_COWBELL, 0, .4f),
    I(K_METAL, 2800, MP_TRIANGLE, 0, .5f), I(K_METAL, 900, MP_AGOGO, 0, .3f),
    I(K_METAL, 680, MP_AGOGO, 0, .4f), I(K_METAL, 1500, MP_GLOCKENSPIEL, 0, 0),
    I(K_CYM, 0, CYMBAL_SPLASH, 0, -.35f), I(K_CYM, 0, CYMBAL_CRASH, 0, -.55f),
    I(K_CYM, 0, CYMBAL_RIDE, 0, .5f),  I(K_CYM, 0, CYMBAL_CHINA, 0, .6f),
    I(K_HAT_C, 0, 0, 0, .35f),         I(K_HAT_O, 0, 0, 0, .35f),
    I(K_SHAKER, 8000, .25f, 1.0f, .5f), I(K_METAL, 450, MP_AGOGO, 0, -.3f),
    I(K_METAL, 2000, MP_GLOCKENSPIEL, 0, .2f), I(K_METAL, 1200, MP_GLOCKENSPIEL, 0, -.2f),
};

/* Salsa: congas, bongos, timbales, cascara, campana, clave, guiro, maracas, cabasa */
static const PDInstr KIT_SALSA[16] =
{
    I(K_MEMB, 125, .85f, 0, -.3f),     I(K_MEMB, 160, .75f, 0, -.1f),     /* tumba, conga      */
    I(K_MEMB, 205, .65f, 0, .15f),     I(K_MEMB, 160, .30f, 1, .3f),      /* quinto, conga slap*/
    I(K_MEMB, 205, .25f, 2, .2f),      I(K_MEMB, 450, .24f, 3, -.3f),     /* conga mute, bongo hi */
    I(K_MEMB, 340, .28f, 3, -.45f),    I(K_MEMB, 520, .50f, 8, .45f),     /* bongo low, timbale hi */
    I(K_MEMB, 390, .55f, 8, .3f),      I(K_MEMB, 520, .18f, 9, .4f),      /* timbale low, paila (rim) */
    I(K_METAL, 1500, MP_SHELL, 0, .5f),I(K_METAL, 400, MP_COWBELL, 1.4f, .55f), /* cascara, campana */
    I(K_WOOD, 2400, .07f, .15f, 0),    I(K_GUIRO, 4800, 14, .024f, .3f),  /* clave, guiro      */
    I(K_SHAKER, 6000, .12f, .9f, -.5f),I(K_SHAKER, 4500, .30f, .8f, .55f),/* maracas, cabasa   */
};

/* Orchestral: four timpani, bass drum, snare, field drum, gong, tam-tam,
   suspended cymbal, piatti, finger cymbals, bells, sleigh bells, castanets */
static const PDInstr KIT_ORCH[16] =
{
    I(K_MEMB, 73, 3.2f, 10, -.35f),    I(K_MEMB, 92, 2.8f, 10, -.20f),    /* timpani 1, 2 */
    I(K_MEMB, 110, 2.4f, 10, .05f),    I(K_MEMB, 130, 2.0f, 10, .20f),    /* timpani 3, 4 */
    I(K_KICK, 44, 1.6f, .80f, 0),      I(K_SNARE, 185, 0, .34f, .05f),    /* bass drum, snare */
    I(K_SNARE, 150, 0, .52f, .15f),    I(K_METAL, 70, MP_GONG, 0, .10f),  /* field drum, gong */
    I(K_METAL, 52, MP_GONG, 1.25f, -.20f), I(K_CYM, 0, CYMBAL_CRASH, 0, -.30f), /* tam-tam, suspended cymbal */
    I(K_CYM, 0, CYMBAL_CRASH, 0, .30f), I(K_METAL, 3400, MP_TRIANGLE, .30f, .35f), /* piatti, finger cymbals */
    I(K_METAL, 2800, MP_TRIANGLE, 0, .45f), I(K_METAL, 520, MP_TUBULAR, 0, -.35f),  /* triangle, tubular bells */
    I(K_SHAKER, 9500, .45f, 1.0f, .45f), I(K_WOOD, 2600, .05f, .30f, -.25f),        /* sleigh bells, castanets */
};

/* Folk: the traditional hand and body percussion set. Pads follow the order
   bodhrán, bones, spoons, tambourine, washboard, Jew's harp, wood block, claves,
   castanets, tabor, cajón, cowbell, triangle, rattle, dulcimer hammers, stomp board. */
static const PDInstr KIT_FOLK[16] =
{
    I(K_MEMB, 88, .62f, 11, -.25f),        /* bodhrán: low frame drum       */
    I(K_WOOD, 1850, .045f, .55f, -.15f),   /* bones: hard wooden clack      */
    I(K_METAL, 2800, MP_TRIANGLE, .075f, .12f), /* spoons: short metal click */
    I(K_SHAKER, 7600, .22f, 1.0f, .40f),   /* tambourine: jingles           */
    I(K_GUIRO, 5200, 16, .020f, -.30f),    /* washboard: scraped ticks      */
    I(K_METAL, 116, MP_TONGUE, 1.25f, -.10f), /* Jew's harp: plucked tongue */
    I(K_WOOD, 1100, .090f, .25f, -.10f),   /* wood block                    */
    I(K_WOOD, 2400, .060f, .15f, .15f),    /* claves                        */
    I(K_WOOD, 2800, .045f, .35f, .30f),    /* castanets                     */
    I(K_MEMB, 140, .58f, 4, -.35f),        /* tabor: small rope drum        */
    I(K_MEMB, 92, .32f, 5, .20f),          /* cajón: box-drum bass          */
    I(K_METAL, 540, MP_COWBELL, 0, .35f),  /* cowbell                       */
    I(K_METAL, 2800, MP_TRIANGLE, 0, .45f),/* triangle                      */
    I(K_SHAKER, 5200, .34f, .8f, -.50f),   /* rattle: seed shaker           */
    I(K_WOOD, 620, .14f, .30f, -.25f),     /* hammer on the dulcimer frame  */
    I(K_KICK, 55, 1.8f, .30f, 0),          /* foot stomp board              */
};
#undef I

/* General MIDI percussion, notes 35..81. kind K_NONE = no voice for that sound. */
#define I(k, f, a, b, p) { k, f, a, b, p, 1.0f, 0, 0 }
static const PDInstr GM_DRUMS[47] =
{
    /* 35 */ I(K_KICK, 48, 2.0f, .40f, 0),        /* acoustic bass drum */
    /* 36 */ I(K_KICK, 52, 2.2f, .45f, 0),        /* bass drum 1        */
    /* 37 */ I(K_WOOD, 900, .06f, .5f, -.1f),     /* side stick         */
    /* 38 */ I(K_SNARE, 190, 0, .30f, .05f),      /* acoustic snare     */
    /* 39 */ I(K_CLAP, 0, 0, 0, 0),               /* hand clap          */
    /* 40 */ I(K_SNARE, 205, 0, .26f, .05f),      /* electric snare     */
    /* 41 */ I(K_MEMB, 88, .75f, 4, .35f),        /* low floor tom      */
    /* 42 */ I(K_HAT_C, 0, 0, 0, .35f),           /* closed hi-hat      */
    /* 43 */ I(K_MEMB, 102, .70f, 4, .30f),       /* high floor tom     */
    /* 44 */ I(K_HAT_C, 0, 0, 0, .35f),           /* pedal hi-hat       */
    /* 45 */ I(K_MEMB, 120, .65f, 4, .20f),       /* low tom            */
    /* 46 */ I(K_HAT_O, 0, 0, 0, .35f),           /* open hi-hat        */
    /* 47 */ I(K_MEMB, 148, .58f, 4, 0),          /* low-mid tom        */
    /* 48 */ I(K_MEMB, 180, .52f, 4, -.15f),      /* hi-mid tom         */
    /* 49 */ I(K_CYM, 0, CYMBAL_CRASH, 0, -.55f), /* crash 1            */
    /* 50 */ I(K_MEMB, 215, .48f, 4, -.30f),      /* high tom           */
    /* 51 */ I(K_CYM, 0, CYMBAL_RIDE, 0, .5f),    /* ride 1             */
    /* 52 */ I(K_CYM, 0, CYMBAL_CHINA, 0, .6f),   /* chinese cymbal     */
    /* 53 */ I(K_METAL, 1800, MP_GLOCKENSPIEL, .6f, .5f), /* ride bell  */
    /* 54 */ I(K_SHAKER, 7500, .25f, 1.0f, .5f),  /* tambourine         */
    /* 55 */ I(K_CYM, 0, CYMBAL_SPLASH, 0, -.35f),/* splash             */
    /* 56 */ I(K_METAL, 540, MP_COWBELL, 0, .15f),/* cowbell            */
    /* 57 */ I(K_CYM, 0, CYMBAL_CRASH, 0, .55f),  /* crash 2            */
    /* 58 */ I(K_SHAKER, 3500, .60f, .9f, 0),     /* vibraslap          */
    /* 59 */ I(K_CYM, 0, CYMBAL_RIDE, 0, .4f),    /* ride 2             */
    /* 60 */ I(K_MEMB, 450, .24f, 3, -.30f),      /* hi bongo           */
    /* 61 */ I(K_MEMB, 340, .28f, 3, -.45f),      /* low bongo          */
    /* 62 */ I(K_MEMB, 205, .25f, 2, .15f),       /* mute hi conga      */
    /* 63 */ I(K_MEMB, 205, .65f, 0, .15f),       /* open hi conga      */
    /* 64 */ I(K_MEMB, 125, .85f, 0, -.30f),      /* low conga          */
    /* 65 */ I(K_MEMB, 520, .50f, 8, .45f),       /* high timbale       */
    /* 66 */ I(K_MEMB, 390, .55f, 8, .3f),        /* low timbale        */
    /* 67 */ I(K_METAL, 900, MP_AGOGO, 0, .3f),   /* high agogo         */
    /* 68 */ I(K_METAL, 680, MP_AGOGO, 0, .4f),   /* low agogo          */
    /* 69 */ I(K_SHAKER, 4500, .30f, .8f, .55f),  /* cabasa             */
    /* 70 */ I(K_SHAKER, 6000, .12f, .9f, -.5f),  /* maracas            */
    /* 71 */ I(K_WHISTLE, 2700, .12f, 0, 0),      /* short whistle      */
    /* 72 */ I(K_WHISTLE, 2500, .50f, 0, 0),      /* long whistle       */
    /* 73 */ I(K_GUIRO, 4800, 4, .018f, .3f),     /* short guiro        */
    /* 74 */ I(K_GUIRO, 4800, 14, .024f, .3f),    /* long guiro         */
    /* 75 */ I(K_WOOD, 2400, .07f, .15f, 0),      /* claves             */
    /* 76 */ I(K_WOOD, 1100, .10f, .12f, -.3f),   /* hi wood block      */
    /* 77 */ I(K_WOOD, 800, .12f, .12f, -.15f),   /* low wood block     */
    /* 78 */ I(K_CUICA, 300, .25f, 1, .2f),       /* mute cuica         */
    /* 79 */ I(K_CUICA, 330, .55f, 0, .2f),       /* open cuica         */
    /* 80 */ I(K_METAL, 2800, MP_TRIANGLE, .12f, .5f), /* mute triangle */
    /* 81 */ I(K_METAL, 2800, MP_TRIANGLE, 0, .5f),    /* open triangle */
};
#undef I

/* Salsa program: the kit notes that a Latin part would not use become the timbale set */
static const PDInstr SALSA_RIM_HI  = { K_MEMB, 520, .18f, 9, .4f, 1.0f, 0, 0, 0 };
static const PDInstr SALSA_RIM_LO  = { K_MEMB, 390, .18f, 9, .3f, 1.0f, 0, 0, 0 };
static const PDInstr SALSA_BELL    = { K_METAL, 850, MP_COWBELL, .7f, .15f, 1.0f, 0, 0, 0 };

static const PDInstr *salsa_override(int note)
{
    switch (note)
    {
    case 37: return &KIT_SALSA[10];    /* side stick  -> cascara (timbale shell) */
    case 38: return &SALSA_RIM_HI;     /* snare       -> timbale rim shot, high  */
    case 40: return &SALSA_RIM_LO;     /* elec. snare -> timbale rim shot, low   */
    case 53: return &SALSA_BELL;       /* ride bell   -> bongo bell              */
    case 56: return &KIT_SALSA[11];    /* cowbell     -> campana (mambo bell)    */
    default: return 0;
    }
}

/* Wood Perc program: the drum-kit voices become the wooden family */
static const PDInstr *wood_override(int note)
{
    switch (note)
    {
    case 35: case 36: return &KIT_WOOD[3];     /* cajon bass  */
    case 38: case 40: return &KIT_WOOD[4];     /* cajon slap  */
    case 37:          return &KIT_WOOD[5];     /* cajon tap   */
    case 41:          return &KIT_WOOD[7];     /* slit drum low */
    case 43:          return &KIT_WOOD[6];     /* slit drum hi  */
    case 45:          return &KIT_WOOD[14];    /* block 330   */
    case 47:          return &KIT_WOOD[13];    /* block 450   */
    case 48:          return &KIT_WOOD[12];    /* block 600   */
    case 50:          return &KIT_WOOD[15];    /* block 1.5k  */
    default:          return 0;
    }
}

/* Folk program: keep a General MIDI drum track sensible by pointing its notes
   at the folk instruments that best stand in for each drum-kit voice. */
static const PDInstr *folk_override(int note)
{
    switch (note)
    {
    case 35: case 36: return &KIT_FOLK[15]; /* bass drum  -> stomp board      */
    case 37:          return &KIT_FOLK[7];  /* side stick -> claves           */
    case 38: case 40: return &KIT_FOLK[0];  /* snare      -> bodhrán          */
    case 39:          return &KIT_FOLK[13]; /* hand clap  -> rattle           */
    case 41:          return &KIT_FOLK[9];  /* floor tom  -> tabor            */
    case 42: case 44: return &KIT_FOLK[3];  /* hats       -> tambourine       */
    case 43:          return &KIT_FOLK[2];  /* floor tom  -> spoons           */
    case 45:          return &KIT_FOLK[9];  /* low tom    -> tabor            */
    case 46:          return &KIT_FOLK[13]; /* open hat   -> rattle           */
    case 47:          return &KIT_FOLK[6];  /* low-mid    -> wood block       */
    case 48:          return &KIT_FOLK[8];  /* hi-mid     -> castanets        */
    case 49:          return &KIT_FOLK[3];  /* crash 1    -> tambourine       */
    case 50:          return &KIT_FOLK[0];  /* high tom   -> bodhrán          */
    case 51:          return &KIT_FOLK[1];  /* ride 1     -> bones            */
    case 52:          return &KIT_FOLK[2];  /* china      -> spoons           */
    case 53:          return &KIT_FOLK[14]; /* ride bell  -> dulcimer hammer  */
    case 54:          return &KIT_FOLK[3];  /* tambourine -> tambourine       */
    case 55:          return &KIT_FOLK[2];  /* splash     -> spoons           */
    case 56:          return &KIT_FOLK[11]; /* cowbell    -> cowbell          */
    case 57:          return &KIT_FOLK[3];  /* crash 2    -> tambourine       */
    case 58:          return &KIT_FOLK[4];  /* vibraslap  -> washboard        */
    case 59:          return &KIT_FOLK[1];  /* ride 2     -> bones            */
    case 60: case 61: return &KIT_FOLK[12]; /* bongos     -> triangle         */
    case 62:          return &KIT_FOLK[6];  /* mute conga -> wood block       */
    case 63: case 64: return &KIT_FOLK[10]; /* congas     -> cajón            */
    case 65: case 66: return &KIT_FOLK[8];  /* timbales   -> castanets        */
    case 67: case 68: return &KIT_FOLK[11]; /* agogos     -> cowbell          */
    case 69: case 70: return &KIT_FOLK[4];  /* cabasa, maracas -> washboard   */
    case 71: case 72: return &KIT_FOLK[9];  /* whistles   -> tabor            */
    case 73: case 74: return &KIT_FOLK[4];  /* guiro      -> washboard        */
    case 75:          return &KIT_FOLK[7];  /* claves     -> claves           */
    case 76: case 77: return &KIT_FOLK[6];  /* wood blocks-> wood block       */
    case 78: case 79: return &KIT_FOLK[5];  /* cuicas     -> Jew's harp       */
    case 80: case 81: return &KIT_FOLK[12]; /* triangle   -> triangle         */
    default:          return 0;
    }
}


/* conga / bongo membrane: three partials with their own ring times, a pitch
   drop at the strike, and a band-passed noise "slap" */
typedef struct { float ratio[3], amp[3], tfac[3], drop, dropT, slap, slapFc, slapT; } MembSpec;

static const MembSpec MEMB[12] =
{
    /* conga open */ { {1, 1.98f, 2.96f}, {1, .35f, .15f}, {1, .45f, .25f}, .08f, .035f, .25f, 2200, .025f },
    /* conga slap */ { {1, 2.00f, 3.00f}, {.6f, .5f, .35f}, {.4f, .25f, .15f}, .04f, .020f, 1.0f, 3000, .025f },
    /* conga mute */ { {1, 2.00f, 3.00f}, {1, .2f, .05f}, {.25f, .15f, .1f}, .05f, .020f, .3f, 2500, .025f },
    /* bongo      */ { {1, 2.30f, 3.60f}, {1, .5f, .25f}, {1, .4f, .2f}, .10f, .020f, .5f, 4200, .025f },
    /* tom        */ { {1, 1.59f, 2.14f}, {1, .45f, .25f}, {1, .5f, .3f}, .18f, .040f, .55f, 3500, .030f },
    /* cajon bass */ { {1, 1.90f, 2.90f}, {1, .30f, .15f}, {1, .4f, .2f}, .50f, .030f, .35f, 1500, .040f },
    /* cajon slap */ { {1, 1.60f, 2.30f}, {.5f, .5f, .4f}, {.3f, .2f, .12f}, .10f, .015f, 1.2f, 3200, .090f },
    /* cajon tap  */ { {1, 2.10f, 3.20f}, {.8f, .4f, .2f}, {.25f, .15f, .1f}, .08f, .020f, .5f, 2500, .040f },
    /* timbale    */ { {1, 1.70f, 2.60f}, {1, .45f, .25f}, {1, .45f, .25f}, .06f, .020f, .5f, 5000, .020f },
    /* timbale rim*/ { {1, 2.40f, 3.90f}, {.4f, .6f, .5f}, {.3f, .2f, .12f}, .03f, .010f, 1.3f, 6000, .050f },
    /* timpani    */ { {1, 1.50f, 2.02f}, {1, .5f, .22f}, {1, .55f, .32f}, .06f, .045f, .35f, 1800, .035f },
    /* frame drum */ { {1, 1.83f, 2.71f}, {1, .42f, .22f}, {1, .50f, .30f}, .12f, .035f, .55f, 2800, .030f },
};

typedef struct
{
    uint8_t preset, body;
    float bodyAmt, attack, t60, sustain, release, rotor, tick;
} PDBarSpec;

/* indexed by program - PD_STEEL_DRUM */
static const PDBarSpec BARS[8] =
{
    { MP_STEEL,        BODY_METAL, .35f, .001f, 2.4f, 0.0f, 1.0f, 0.0f, .30f },
    { MP_HANDPAN,      BODY_METAL, .30f, .002f, 4.0f, 0.0f, 1.2f, 0.0f, .20f },
    { MP_TONGUE,       BODY_WOOD,  .45f, .001f, 1.8f, 0.0f, 0.5f, 0.0f, .30f },
    { MP_MARIMBA,      BODY_TUBE,  .50f, .001f, 1.3f, 0.0f, 0.4f, 0.0f, .50f },
    { MP_VIBRAPHONE,   BODY_TUBE,  .45f, .002f, 5.0f, 0.6f, 1.2f, 1.0f, .25f },
    { MP_TUBULAR,      BODY_TUBE,  .30f, .002f, 8.0f, 0.0f, 2.0f, 0.0f, .30f },
    { MP_GLOCKENSPIEL, BODY_NONE,  .00f, .001f, 3.0f, 0.0f, 1.0f, 0.0f, .60f },
    { MP_XYLOPHONE,    BODY_WOOD,  .40f, .001f, 1.1f, 0.0f, 0.4f, 0.0f, .70f },
};

static const PDInstr BAR_INSTR = { K_BAR, 0, 0, 0, 0, 1.0f, 0, 0, 0 };

static const float KIND_GAIN[18] =
{ 0, .9f, .7f, .55f, .75f, .75f, .35f, .8f, .8f, .30f, .5f, .40f, .85f, .55f, .50f, .35f, .85f, .55f };

/* ---- voice ------------------------------------------------------------- */

typedef struct
{
    int active, inNote, kind, group, sustains;
    uint32_t age, life;
    float amp, gainL, gainR;
    float s[24];                 /* scratch state of the exciter / generator */
    Envelope env;
    KarplusResonator karplus;
    ModalResonator modal;
    CymbalBank cymbal;
    BodyModel body;
} PDVoice;

static float g_sr = 48000.0f, g_invSr = 1.0f / 48000.0f;
static physical_drummer_ctrl g_ctrl;
static int g_program;
static PDVoice g_voices[PD_MAX_VOICES];
static uint32_t g_ageCounter;
static int g_voiceCount;
static PDReverb g_reverb;

/* Ensemble effect: one hit spawns several players (see note_on). Delayed
   copies wait here for their start sample (checked per audio block). */
typedef struct
{
    const PDInstr *in;
    int pad, note;
    float vel, tuneSt, panDelta;
    uint32_t at;
} PDPending;
#define PD_MAX_PENDING 64
static PDPending g_pend[PD_MAX_PENDING];
static int g_pendN;
static uint32_t g_samplePos;

/* Drum Designer: designed instruments that replace the factory ones. kind 0 = factory. */
static PDInstr g_slots[PD_FOLK + 1][16];
static PDGeometry g_geo[PD_FOLK + 1][16];       /* geometry of K_GEOM slots     */
static PDCymGeometry g_cym[PD_FOLK + 1][16];    /* geometry of K_GEOM_CYM slots */

static int dz_kind_ok(int k) { return (k >= K_KICK && k <= K_SHAKER) || (k >= K_MEMB && k <= K_GEOM_CYM); }

/* Which General MIDI notes each pad stands for, so a designed pad also changes those notes.
   Index: 0 rock/jazz/brush, 1 latin, 2 wood, 3 metal, 4 salsa, 5 orchestral, 6 folk. */
static const uint8_t GM_LINK[7][16][2] =
{
    { {35,36},{38,40},{42,44},{46,0},{50,0},{47,0},{45,0},{49,57},{51,59},{56,0},{39,0},{37,0},{55,0},{52,0},{60,0},{63,0} },
    { {64,0},{0,0},{63,0},{0,0},{61,0},{60,0},{0,0},{56,0},{76,0},{77,0},{75,0},{81,0},{67,0},{68,0},{70,0},{69,0} },
    { {76,0},{77,0},{75,0},{35,36},{38,40},{37,0},{43,0},{41,0},{74,0},{69,0},{0,0},{0,0},{48,0},{47,0},{45,0},{50,0} },
    { {0,0},{56,0},{81,0},{67,0},{68,0},{0,0},{55,0},{49,57},{51,59},{52,0},{42,44},{46,0},{54,0},{0,0},{0,0},{0,0} },
    { {64,0},{0,0},{63,0},{0,0},{62,0},{60,0},{61,0},{65,0},{66,0},{38,0},{37,0},{56,0},{75,0},{74,0},{70,0},{69,0} },
    { {41,0},{43,0},{45,0},{47,0},{35,36},{38,0},{40,0},{52,0},{57,0},{49,0},{55,0},{0,0},{81,0},{59,0},{54,0},{37,0} },
    { {38,40},{51,59},{43,55},{42,44},{73,74},{78,79},{76,77},{75,37},{65,66},{41,45},{63,64},{56,67},{80,81},{46,39},{53,0},{35,36} },
};

static int gm_link_table(int program)
{
    switch (program)
    {
    case PD_LATIN:      return 1;
    case PD_WOOD:       return 2;
    case PD_METAL:      return 3;
    case PD_SALSA:      return 4;
    case PD_ORCHESTRAL: return 5;
    case PD_FOLK:       return 6;
    default:            return 0;
    }
}

static float scale_bright(void)   { return 0.3f + 1.4f * g_ctrl.brightness; }
static float scale_decay(void)    { return 0.25f + 1.5f * g_ctrl.decay; }
static float scale_metallic(void) { return 0.5f + g_ctrl.metallic; }

static void voice_choke(PDVoice *v, float seconds)
{
    envelope_choke(&v->env, seconds);
    v->sustains = 0;
}

static PDVoice *allocate_voice(void)
{
    int i, best = 0;
    float bestLevel = 1e9f;
    for (i = 0; i < PD_MAX_VOICES; i++)
        if (!g_voices[i].active) return &g_voices[i];
    /* steal the quietest voice, oldest on ties */
    for (i = 0; i < PD_MAX_VOICES; i++)
    {
        float lv = g_voices[i].env.value;
        if (lv < bestLevel || (lv == bestLevel && g_voices[i].age < g_voices[best].age))
        { bestLevel = lv; best = i; }
    }
    return &g_voices[best];
}

/* Incoming note -> instrument.
   35..81   General MIDI percussion (Wood Perc swaps the drum voices for wooden ones)
   84..99   the 16-pad layout of the current program (device pads / Editor grid)
   anything else in a pad program is silent. Keyboard programs play any note as a pitch. */
static const PDInstr *instrument_for(int program, int note, int *pad)
{
    *pad = -1;
    if (!pd_is_pad_preset(program)) return &BAR_INSTR;

    if (note >= PD_PAD_NOTE_BASE && note < PD_PAD_NOTE_BASE + 16)
    {
        *pad = note - PD_PAD_NOTE_BASE;
        if (g_slots[program][*pad].kind) return &g_slots[program][*pad];
        switch (program)
        {
        case PD_LATIN: return &KIT_LATIN[*pad];
        case PD_WOOD:  return &KIT_WOOD[*pad];
        case PD_METAL: return &KIT_METAL[*pad];
        case PD_SALSA: return &KIT_SALSA[*pad];
        case PD_ORCHESTRAL: return &KIT_ORCH[*pad];
        case PD_FOLK:  return &KIT_FOLK[*pad];
        default:       return &KIT_ROCK[*pad];
        }
    }
    if (note >= 35 && note <= 81)
    {
        /* a designed pad also answers the General MIDI notes it stands for */
        const uint8_t (*lk)[2] = GM_LINK[gm_link_table(program)];
        int i;
        for (i = 0; i < 16; i++)
            if (g_slots[program][i].kind && (lk[i][0] == note || lk[i][1] == note))
                return &g_slots[program][i];
    }
    if (note >= 35 && note <= 81)
    {
        const PDInstr *w = (program == PD_WOOD) ? wood_override(note)
                         : (program == PD_SALSA) ? salsa_override(note)
                         : (program == PD_FOLK) ? folk_override(note) : 0;
        const PDInstr *g = w ? w : &GM_DRUMS[note - 35];
        return g->kind == K_NONE ? 0 : g;
    }
    return 0;
}

/* membrane generator state: pitch drop, three partials, band-passed slap (see voice_sample) */
static void memb_setup(PDVoice *v, const MembSpec *ms, float f0, float t60, float ds, float upper, float slapLevel)
{
    int k;
    v->s[0] = 1.0f;                                   /* pitch-drop envelope */
    v->s[1] = pd_t60_coef(ms->dropT * 6.9f, g_sr);
    v->s[2] = f0;
    v->s[3] = ms->drop;
    for (k = 0; k < 3; k++)
    {
        v->s[7 + k]  = ms->amp[k] * (k ? upper : 1.0f);
        v->s[10 + k] = pd_t60_coef(t60 * ds * ms->tfac[k], g_sr);
        v->s[13 + k] = ms->ratio[k];
    }
    v->s[16] = 1.0f;                                  /* slap */
    v->s[17] = pd_t60_coef(ms->slapT, g_sr);
    v->s[19] = pd_lp_coef(ms->slapFc * 0.5f, g_sr);
    v->s[21] = pd_lp_coef(ms->slapFc * 1.6f, g_sr);
    v->s[22] = slapLevel;
}

static void set_body(PDVoice *v, BodyType t, float amount)
{
    body_set_type(&v->body, t);
    body_set_q(&v->body, g_ctrl.body_q);
    body_set_amount(&v->body, amount);
}

static int program_bar_index(void)
{
    int i = g_program - PD_STEEL_DRUM;
    return i < 0 ? 0 : (i > 7 ? 7 : i);
}

/* Build and trigger one voice. vel is 0..1 (already humanised).
   panDelta spreads ensemble copies across the stereo field. */
static void voice_start(PDVoice *v, const PDInstr *in, int pad, int note,
                        float vel, float tuneSt, float panDelta)
{
    float ds = scale_decay(), hard, tm, bodyAmt, pan, f;
    int kind = in->kind;
    int brush = (g_program == PD_BRUSH_KIT);
    int jazz = (g_program == PD_JAZZ_KIT);

    v->active = 1;
    v->inNote = note;
    v->kind = kind;
    v->group = 0;
    v->sustains = 0;
    v->age = ++g_ageCounter;
    v->life = 0;
    pd_zerof(v->s, 24);
    envelope_init(&v->env, g_sr);
    karplus_init(&v->karplus, g_sr);
    modal_init(&v->modal, g_sr);
    cymbal_init(&v->cymbal, g_sr);
    body_init(&v->body, g_sr);

    hard = pd_clampf(g_ctrl.hardness * 0.6f + vel * 0.5f, 0.0f, 1.0f);
    tm = pd_st2ratio(tuneSt);
    bodyAmt = pd_clampf(g_ctrl.body, 0.0f, 1.0f);
    v->amp = vel * (0.5f + 0.5f * vel) * KIND_GAIN[kind] * (in->gain > 0.0f ? in->gain : 1.0f);
    if (brush && (kind == K_HAT_C || kind == K_HAT_O || kind == K_CYM)) v->amp *= 0.6f;

    pan = in->pan;
    if (kind == K_BAR) pan = pd_clampf(((float)note - 60.0f) / 36.0f, -1.0f, 1.0f) * 0.6f;
    pan = pd_clampf(pan + panDelta, -1.0f, 1.0f);
    pan *= (0.2f + 0.8f * g_ctrl.width);
    {
        double a = (double)(pan * 0.5f + 0.5f) * PD_PI * 0.5;
        v->gainL = (float)pd_cos_d(a);
        v->gainR = (float)pd_sin_d(a);
    }

    switch (kind)
    {
    case K_KICK:
        f = in->freq * tm * (jazz ? 1.25f : 1.0f);
        v->s[3] = f;
        v->s[4] = in->p1;
        v->s[1] = 1.0f;
        v->s[2] = pd_t60_coef(0.09f, g_sr);          /* pitch sweep    */
        v->s[5] = 1.0f;
        v->s[6] = pd_t60_coef(0.012f, g_sr);          /* click          */
        v->s[8] = 0.45f * hard * (0.5f + g_ctrl.brightness);
        set_body(v, BODY_DRUMSHELL, bodyAmt * 0.7f);
        envelope_set_adsr(&v->env, 0.001f, in->p2 * ds * (jazz ? 0.7f : 1.0f), 0.0f, 0.05f);
        break;

    case K_SNARE:
        v->s[7] = in->freq * tm;
        v->s[1] = 1.0f;
        v->s[2] = pd_t60_coef(0.14f, g_sr);
        v->s[4] = pd_lp_coef(brush ? 3500.0f : 1800.0f, g_sr);
        v->s[5] = (brush ? 0.45f : 0.85f) * (0.4f + g_ctrl.brightness);
        v->s[6] = brush ? 0.05f : 0.55f * (0.5f + hard);
        set_body(v, BODY_DRUMSHELL, bodyAmt * 0.6f);
        envelope_set_adsr(&v->env, brush ? 0.02f : 0.001f, in->p2 * ds * (brush ? 0.8f : 1.0f), 0.0f, 0.08f);
        break;

    case K_CLAP:
        v->s[4] = pd_lp_coef(1000.0f, g_sr);
        v->s[5] = pd_lp_coef(3800.0f, g_sr);
        v->s[6] = pd_t60_coef(0.006f, g_sr);          /* burst decay    */
        v->s[7] = pd_t60_coef(0.10f, g_sr);           /* tail decay     */
        envelope_set_adsr(&v->env, 0.001f, 0.30f * ds, 0.0f, 0.05f);
        break;

    case K_HAT_C:
    case K_HAT_O:
    {
        int type = (kind == K_HAT_C) ? CYMBAL_HIHAT_CLOSED : CYMBAL_HIHAT_OPEN;
        v->group = (kind == K_HAT_O) ? 1 : 0;
        cymbal_configure(&v->cymbal, type, ds, g_ctrl.brightness, g_ctrl.metallic);
        cymbal_strike(&v->cymbal, 1.0f, type);
        envelope_set_adsr(&v->env, 0.001f, cymbal_t60(type) * ds * 1.5f, 0.0f, 0.02f);
        break;
    }

    case K_CYM:
        cymbal_configure(&v->cymbal, (int)in->p1, ds, g_ctrl.brightness, g_ctrl.metallic);
        cymbal_strike(&v->cymbal, 1.0f, (int)in->p1);
        envelope_set_adsr(&v->env, 0.001f, cymbal_t60((int)in->p1) * ds * 1.5f, 0.0f, 0.3f);
        break;

    case K_SKIN:
    case K_WOOD:
        f = in->freq * tm * (jazz && kind == K_SKIN ? 1.1f : 1.0f);
        karplus_set_frequency(&v->karplus, f);
        karplus_set_t60(&v->karplus, in->p1 * ds);
        karplus_set_brightness(&v->karplus, pd_clampf(in->p2 * scale_bright(), 0.0f, 1.0f));
        if (kind == K_SKIN) karplus_noise_strike(&v->karplus, 1.0f, hard);
        else karplus_noise_strike(&v->karplus, 1.0f, 0.3f + 0.7f * hard);
        set_body(v, kind == K_SKIN ? BODY_DRUMSHELL : BODY_WOOD, bodyAmt * 0.7f);
        envelope_set_adsr(&v->env, 0.001f, in->p1 * ds + 0.05f, 0.0f, 0.05f);
        break;

    case K_MEMB:
    {
        int mv = (int)in->p2;
        const MembSpec *ms = &MEMB[mv < 0 ? 0 : (mv > 11 ? 11 : mv)];
        float upH = 0.6f + 0.8f * hard;
        int k;
        if (mv == 4) v->amp *= 0.6f;      /* toms: keep them below the kick */
        if (mv == 6) v->amp *= 0.5f;      /* cajon slap is mostly noise: tame it */
        if (mv == 9) v->amp *= 0.5f;      /* timbale rim shot: very bright, tame it */
        if (mv == 11) v->amp *= 0.9f;     /* frame drum sits under the stomp board */
        memb_setup(v, ms, in->freq * tm * (jazz && mv == 4 ? 1.1f : 1.0f), in->p1, ds, upH,
                   ms->slap * (0.3f + hard) * (0.5f + g_ctrl.brightness));
        (void)k;
        set_body(v, (mv >= 8 && mv <= 10) ? BODY_METAL : ((mv >= 5 && mv <= 7) ? BODY_BOX : BODY_DRUMSHELL),
                 bodyAmt * ((mv >= 8 && mv <= 10) ? 0.7f : ((mv >= 5 && mv <= 7) ? 0.8f : 0.6f)));
        envelope_set_adsr(&v->env, 0.001f, in->p1 * ds + 0.05f, 0.0f, 0.05f);
        break;
    }

    case K_GEOM:
    {
        /* geometry drum: size, shape, tension, damping, material and strike position decide the sound */
        PDAcousticParams ap;
        MembSpec ms;
        float bright, upper, qn, wires;
        int k;
        if (!in->geo) { v->active = 0; return; }
        pd_geom_calculate(in->geo, &ap);
        wires = pd_clampf(in->geo->wires, 0.0f, 1.0f);
        for (k = 0; k < 3; k++)
        {
            static const float TF_MEMB[3] = { 1.0f, 0.5f, 0.3f }, TF_RING[3] = { 1.0f, 0.7f, 0.5f };
            const int ringing = (in->geo->shape == SHAPE_BELL || in->geo->shape == SHAPE_BAR || in->geo->shape == SHAPE_TUBE);
            float m = (k == 0) ? ap.mode1 : (k == 1 ? ap.mode2 : ap.mode3);
            ms.ratio[k] = m / ap.pitchHz;
            ms.tfac[k] = ringing ? TF_RING[k] : TF_MEMB[k];
        }
        bright = pd_clampf(ap.brightness, 0.0f, 1.5f);
        upper = (0.3f + 1.4f * ap.attack) * (0.5f + 0.5f * bright);      /* edge hits and bright skins: more top */
        ms.amp[0] = 1.0f; ms.amp[1] = 0.45f; ms.amp[2] = 0.25f;
        /* loose skins glide down after the hit; bars, bells and tubes do not */
        ms.drop = (in->geo->shape == SHAPE_CYLINDER || in->geo->shape == SHAPE_BOX)
                  ? 0.02f + 0.12f * (1.0f - pd_clampf(in->geo->tension, 0.0f, 1.0f)) : 0.0f;
        ms.dropT = 0.03f;
        /* wires: a longer broadband buzz layered over the membrane's slap */
        ms.slap = 0.25f + 1.0f * ap.slap + 1.6f * wires;
        ms.slapFc = 1500.0f + 3000.0f * bright + 1500.0f * wires;
        ms.slapT = 0.03f + 0.14f * wires;
        memb_setup(v, &ms, pd_clampf(ap.pitchHz * tm, 20.0f, 6000.0f), ap.t60, ds, upper,
                   ms.slap * (0.3f + hard) * (0.5f + g_ctrl.brightness));
        qn = pd_clampf((ap.bodyQ - 0.5f) / 5.0f, 0.0f, 1.0f);
        body_set_custom(&v->body, ap.bodyHz);
        body_set_q(&v->body, qn);
        body_set_amount(&v->body, bodyAmt * 0.7f);
        envelope_set_adsr(&v->env, 0.001f, ap.t60 * ds + 0.05f, 0.0f, 0.05f);
        break;
    }

    case K_GEOM_CYM:
    {
        /* physical cymbal: diameter, thickness, alloy, bell and strike
           position decide the sound; merged into the profile's CymSpec */
        PDCymParams cp;
        CymSpec spec;
        PDCymGeometry cg;
        int profile;
        if (!in->cymg) { v->active = 0; return; }
        cg = pd_cym_clean(in->cymg);
        profile = cg.profile;
        pd_cym_calculate(&cg, &cp);
        spec = CYM_SPECS[profile];
        spec.fMul = cp.fMul;
        spec.midT60 = cp.midT60;
        spec.hiT60 = cp.hiT60;
        spec.noiseLevel = cp.noise;
        spec.tickLevel = cp.tick;
        spec.ping = cp.ping > 0.0f;
        spec.pingLevel = cp.ping;
        v->group = (profile == CYMBAL_PROFILE_HIHAT_OPEN) ? 1 : 0;
        cymbal_configure_full(&v->cymbal, &spec, ds, cp.brightness, cp.metallic);
        cymbal_strike(&v->cymbal, 1.0f, profile);
        envelope_set_adsr(&v->env, 0.001f,
                          pd_clampf(cp.midT60, 0.02f, 20.0f) * ds * 1.5f, 0.0f, 0.3f);
        break;
    }

    case K_GUIRO:
    {
        /* a scraped, notched gourd: a train of short band-passed noise ticks */
        float period = in->p2 * g_sr;
        v->s[2] = pd_lp_coef(in->freq * 0.5f, g_sr);
        v->s[3] = pd_lp_coef(in->freq * 1.6f, g_sr);
        v->s[4] = period;
        v->s[5] = in->p1;                          /* ticks left      */
        v->s[7] = pd_t60_coef(0.006f, g_sr);
        v->s[8] = 0.0f;
        v->s[10] = period * in->p1 + 0.02f * g_sr; /* scrape length   */
        envelope_set_adsr(&v->env, 0.001f, 0.1f, 0.9f, 0.05f);
        break;
    }

    case K_WHISTLE:
        /* samba whistle: a pure tone with a little vibrato and breath, held then released */
        v->s[1] = in->freq * tm;
        v->s[4] = in->p1 * g_sr;
        envelope_set_adsr(&v->env, 0.012f, 0.08f, 0.85f, 0.05f);
        break;

    case K_CUICA:
        /* friction drum: a rising "oo-ee" glide on a buzzy tone */
        v->s[1] = in->freq * tm;
        v->s[2] = in->p2 > 0.5f ? 0.30f : 0.80f;   /* glide amount: mute / open */
        v->s[3] = in->p1 * g_sr;
        set_body(v, BODY_DRUMSHELL, bodyAmt * 0.3f);
        envelope_set_adsr(&v->env, 0.015f, 0.1f, 0.9f, 0.06f);
        break;

    case K_METAL:
    {
        const ModalPreset *mp = &MODAL_PRESETS[(int)in->p1];
        float up = pd_clampf(scale_bright() * (0.6f + 0.8f * hard) * scale_metallic(), 0.0f, 3.0f);
        float tdm = in->p2 > 0.0f ? in->p2 : 1.0f;      /* e.g. muted triangle, timbales */
        modal_make_preset(&v->modal, (int)in->p1, in->freq * tm, ds * tdm, up);
        modal_strike(&v->modal, 1.0f);
        v->s[0] = 1.0f;
        v->s[1] = pd_t60_coef(0.004f, g_sr);
        if ((int)in->p1 >= MP_WOOD && (int)in->p1 <= MP_SHELL) v->amp *= 1.8f;      /* wooden bars are quiet */
        if ((int)in->p1 == MP_XYLOPHONE) v->amp *= 1.8f;
        v->s[2] = ((int)in->p1 >= MP_WOOD ? 0.7f : 0.35f) * hard;
        set_body(v, ((int)in->p1 == MP_MARIMBA || (int)in->p1 == MP_WOOD || (int)in->p1 == MP_LOG || (int)in->p1 == MP_XYLOPHONE) ? BODY_WOOD : BODY_METAL, bodyAmt * 0.5f);
        envelope_set_adsr(&v->env, 0.001f, mp->t60[0] * ds * tdm + 0.05f, 0.0f, 0.08f);
        break;
    }

    case K_SHAKER:
    {
        float c = in->freq * (0.7f + 0.6f * g_ctrl.brightness);
        v->s[1] = pd_lp_coef(c * 0.6f, g_sr);
        v->s[3] = pd_lp_coef(c * 1.8f, g_sr);
        v->s[4] = 3.0f * in->p2;
        envelope_set_adsr(&v->env, 0.004f + 0.01f * (1.0f - hard), in->p1 * ds, 0.0f, 0.05f);
        break;
    }

    case K_BAR:
    {
        const PDBarSpec *bs = &BARS[program_bar_index()];
        float up = pd_clampf(scale_bright() * (0.6f + 0.8f * hard) * scale_metallic(), 0.0f, 3.0f);
        f = pd_mtof((float)note + g_ctrl.transpose + tuneSt);
        if (f > g_sr * 0.4f) { v->active = 0; return; }
        modal_make_preset(&v->modal, bs->preset, f, ds, up);
        modal_strike(&v->modal, 1.0f);
        v->s[1] = 1.0f;
        v->s[2] = pd_t60_coef(0.006f, g_sr);
        v->s[3] = bs->tick * hard * 0.6f;
        v->s[4] = bs->rotor;
        v->s[5] = 0.0f;
        set_body(v, (BodyType)bs->body, bodyAmt * bs->bodyAmt * 2.0f);
        v->sustains = bs->sustain > 0.0f;
        envelope_set_adsr(&v->env, bs->attack, bs->t60 * ds, bs->sustain, bs->release);
        break;
    }

    default:
        v->active = 0;
        return;
    }
    (void)pad;
    envelope_note_on(&v->env);
}

/* ---- per-sample voice -------------------------------------------------- */

static float voice_sample(PDVoice *v)
{
    float x = 0.0f, e;

    switch (v->kind)
    {
    case K_KICK:
    {
        float pe = v->s[1], f, ce = v->s[5];
        v->s[1] = pe * v->s[2];
        v->s[5] = ce * v->s[6];
        f = v->s[3] * (1.0f + v->s[4] * pe);
        v->s[0] += f * g_invSr;
        if (v->s[0] >= 1.0f) v->s[0] -= 1.0f;
        v->s[7] += 0.25f * (pd_noise() - v->s[7]);
        x = pd_fsin(v->s[0]) + v->s[7] * ce * v->s[8] * 4.0f;
        break;
    }
    case K_SNARE:
    {
        float tone, n, hp;
        v->s[0] += v->s[7] * g_invSr;
        if (v->s[0] >= 1.0f) v->s[0] -= 1.0f;
        tone = pd_fsin(v->s[0]) * v->s[1] * v->s[6];
        v->s[1] *= v->s[2];
        n = pd_noise();
        v->s[3] += v->s[4] * (n - v->s[3]);
        hp = n - v->s[3];
        x = tone + hp * v->s[5];
        break;
    }
    case K_CLAP:
    {
        /* three 10 ms bursts, then a tail */
        int burst = (int)(0.010f * g_sr);
        int t = (int)v->life;
        float n = pd_noise(), hp, bp;
        if (t < 3 * burst && t % burst == 0) v->s[2] = 1.0f;
        if (t == 3 * burst) v->s[3] = 0.6f;
        v->s[0] += v->s[4] * (n - v->s[0]);
        hp = n - v->s[0];
        v->s[1] += v->s[5] * (hp - v->s[1]);
        bp = v->s[1];
        x = bp * (v->s[2] + v->s[3]) * 3.0f;
        v->s[2] *= v->s[6];
        v->s[3] *= v->s[7];
        break;
    }
    case K_HAT_C:
    case K_HAT_O:
    case K_CYM:
    case K_GEOM_CYM:
        x = cymbal_process(&v->cymbal);
        break;
    case K_SKIN:
    case K_WOOD:
        x = karplus_process(&v->karplus);
        break;
    case K_MEMB:
    case K_GEOM:
    {
        float pe = v->s[0], f, n, hp;
        int k;
        v->s[0] = pe * v->s[1];
        f = v->s[2] * (1.0f + v->s[3] * pe);
        for (k = 0; k < 3; k++)
        {
            v->s[4 + k] += f * v->s[13 + k] * g_invSr;
            if (v->s[4 + k] >= 1.0f) v->s[4 + k] -= 1.0f;
            x += pd_fsin(v->s[4 + k]) * v->s[7 + k];
            v->s[7 + k] *= v->s[10 + k];
        }
        n = pd_noise();
        v->s[18] += v->s[19] * (n - v->s[18]);
        hp = n - v->s[18];
        v->s[20] += v->s[21] * (hp - v->s[20]);
        x += v->s[20] * v->s[16] * v->s[22] * 4.0f;
        v->s[16] *= v->s[17];
        break;
    }
    case K_GUIRO:
    {
        float n = pd_noise(), hp;
        if (v->s[5] > 0.0f && v->s[8] <= 0.0f) { v->s[6] = (v->s[5] > 0.0f) ? 1.0f : 0.0f; v->s[8] = v->s[4]; v->s[5] -= 1.0f; }
        v->s[8] -= 1.0f;
        v->s[0] += v->s[2] * (n - v->s[0]);
        hp = n - v->s[0];
        v->s[1] += v->s[3] * (hp - v->s[1]);
        x = v->s[1] * v->s[6] * 3.0f;
        v->s[6] *= v->s[7];
        if ((float)v->life == v->s[10]) envelope_note_off(&v->env);
        break;
    }
    case K_WHISTLE:
    {
        float f, n;
        v->s[2] += 6.0f * g_invSr;
        if (v->s[2] >= 1.0f) v->s[2] -= 1.0f;
        f = v->s[1] * (1.0f + 0.012f * pd_fsin(v->s[2]));
        v->s[0] += f * g_invSr;
        if (v->s[0] >= 1.0f) v->s[0] -= 1.0f;
        n = pd_noise();
        v->s[3] += 0.3f * (n - v->s[3]);
        x = pd_fsin(v->s[0]) * 0.8f + (n - v->s[3]) * 0.08f;
        if ((float)v->life == v->s[4]) envelope_note_off(&v->env);
        break;
    }
    case K_CUICA:
    {
        float frac = (float)v->life / (v->s[3] > 1.0f ? v->s[3] : 1.0f), f, p2, p3;
        if (frac > 1.0f) frac = 1.0f;
        v->s[4] += 5.5f * g_invSr;
        if (v->s[4] >= 1.0f) v->s[4] -= 1.0f;
        f = v->s[1] * (1.0f + v->s[2] * frac * (1.0f - 0.35f * frac)) * (1.0f + 0.012f * pd_fsin(v->s[4]));
        v->s[0] += f * g_invSr;
        if (v->s[0] >= 1.0f) v->s[0] -= 1.0f;
        p2 = v->s[0] * 2.0f; p2 -= (float)(int)p2;
        p3 = v->s[0] * 3.0f; p3 -= (float)(int)p3;
        x = pd_fsin(v->s[0]) + 0.6f * pd_fsin(p2) + 0.35f * pd_fsin(p3) + pd_noise() * 0.04f;
        if ((float)v->life == v->s[3]) envelope_note_off(&v->env);
        break;
    }
    case K_METAL:
        x = modal_process(&v->modal) + pd_noise() * v->s[0] * v->s[2];
        v->s[0] *= v->s[1];
        break;
    case K_SHAKER:
    {
        float n = pd_noise(), hp;
        v->s[0] += v->s[1] * (n - v->s[0]);
        hp = n - v->s[0];
        v->s[2] += v->s[3] * (hp - v->s[2]);
        x = v->s[2] * v->s[4];
        break;
    }
    case K_BAR:
        x = modal_process(&v->modal) + pd_noise() * v->s[1] * v->s[3];
        v->s[1] *= v->s[2];
        if (v->s[4] > 0.0f)     /* vibraphone rotor: 5.5 Hz tremolo */
        {
            v->s[5] += 5.5f * g_invSr;
            if (v->s[5] >= 1.0f) v->s[5] -= 1.0f;
            x *= 1.0f - 0.3f * v->s[4] * (0.5f + 0.5f * pd_fsin(v->s[5]));
        }
        break;
    default:
        break;
    }

    x = body_process(&v->body, x);
    e = envelope_process(&v->env);
    return x * e * v->amp;
}

static void voice_render(PDVoice *v, float *L, float *R, int frames)
{
    int i;
    uint32_t releaseAt = (uint32_t)(g_sr * 15.0f), killAt = (uint32_t)(g_sr * 40.0f);
    for (i = 0; i < frames; i++)
    {
        float s = voice_sample(v);
        L[i] += s * v->gainL;
        R[i] += s * v->gainR;
        v->life++;
        if (v->sustains && v->life == releaseAt) envelope_note_off(&v->env);   /* safety */
        if (v->life > killAt) envelope_choke(&v->env, 0.05f);
        if (!envelope_active(&v->env)) { v->active = 0; break; }
    }
}

/* ---- public API -------------------------------------------------------- */

void physical_drummer_init(float sample_rate)
{
    int i;
    g_sr = sample_rate;
    g_invSr = 1.0f / sample_rate;
    g_program = PD_ROCK_KIT;
    g_ageCounter = 0;
    g_voiceCount = 0;
    g_pendN = 0;
    g_samplePos = 0;
    pd_load_preset(PD_ROCK_KIT, &g_ctrl);
    for (i = 0; i < PD_MAX_VOICES; i++) g_voices[i].active = 0;
    reverb_init(&g_reverb, sample_rate);
}

void physical_drummer_set_ctrl(const physical_drummer_ctrl *c)
{
    if (!c) return;
    g_ctrl.brightness = c->brightness; g_ctrl.decay = c->decay;
    g_ctrl.hardness = c->hardness;     g_ctrl.body = c->body;
    g_ctrl.body_q = c->body_q;         g_ctrl.metallic = c->metallic;
    g_ctrl.humanize = c->humanize;     g_ctrl.reverb = c->reverb;
    g_ctrl.space = c->space;           g_ctrl.width = c->width;
    g_ctrl.tune = c->tune;             g_ctrl.transpose = c->transpose;
    reverb_set_space(&g_reverb, g_ctrl.space);

}

void physical_drummer_design_set(int program, int pad, int kind, float freq,
                                 float p1, float p2, float pan, float level)
{
    PDInstr *d;
    if (program < 0 || program > PD_FOLK || pad < 0 || pad > 15) return;
    d = &g_slots[program][pad];
    if (!dz_kind_ok(kind)) { d->kind = 0; return; }       /* back to the factory sound */
    d->freq = pd_clampf(freq, 20.0f, 12000.0f);
    d->p1 = p1;
    d->p2 = p2;
    d->pan = pd_clampf(pan, -1.0f, 1.0f);
    d->gain = pd_clampf(level, 0.05f, 2.0f);
    d->geo = (kind == K_GEOM) ? &g_geo[program][pad] : 0;
    d->cymg = (kind == K_GEOM_CYM) ? &g_cym[program][pad] : 0;
    d->kind = (uint8_t)kind;                              /* written last: the audio flow sees a whole entry */
}

void physical_drummer_design_set_geometry(int program, int pad, float width, float height, float depth,
                                          float wall, float tension, float damping, float strike,
                                          float wires, int material, int shape)
{
    PDGeometry *g;
    if (program < 0 || program > PD_FOLK || pad < 0 || pad > 15) return;
    g = &g_geo[program][pad];
    g->shape = (PDShape)shape;
    g->material = (PDMaterial)material;
    g->width = width; g->height = height; g->depth = depth;
    g->wallThickness = wall;
    g->tension = tension; g->damping = damping; g->strikePos = strike;
    g->wires = wires;
}

void physical_drummer_design_set_cymbal_geometry(int program, int pad, int profile, int material,
                                                 float diameter, float thickness, float bell,
                                                 float wash, float strike)
{
    PDCymGeometry *g;
    if (program < 0 || program > PD_FOLK || pad < 0 || pad > 15) return;
    g = &g_cym[program][pad];
    g->profile = profile;
    g->material = material;
    g->diameter = diameter;
    g->thickness = thickness;
    g->bell = bell;
    g->wash = wash;
    g->strike = strike;
}

void physical_drummer_design_clear_all(void)
{
    int a, b;
    for (a = 0; a <= PD_FOLK; a++)
        for (b = 0; b < 16; b++) g_slots[a][b].kind = 0;
}

void physical_drummer_design_set_ensemble(int program, int pad, float ens)
{
    if (program < 0 || program > PD_FOLK || pad < 0 || pad > 15) return;
    g_slots[program][pad].ens = pd_clampf(ens, 0.0f, 1.0f);
}

int physical_drummer_design_get(int program, int pad, PDDesignSlot *out)
{
    const PDInstr *d;
    if (!out || program < 0 || program > PD_FOLK || pad < 0 || pad > 15) return 0;
    d = &g_slots[program][pad];
    pd_zero(out, (int)sizeof *out);
    out->kind = d->kind;
    out->freq = d->freq; out->p1 = d->p1; out->p2 = d->p2;
    out->pan = d->pan; out->gain = d->kind ? d->gain : 1.0f;
    out->ens = d->ens;
    if (d->geo) out->geo = *d->geo;
    if (d->cymg) out->cym = *d->cymg;
    return d->kind != 0;
}

void physical_drummer_set_program(int p)
{
    if (p < 0) p = 0;
    if (p >= PD_PRESET_COUNT) p = PD_PRESET_COUNT - 1;
    g_program = p;
}

void physical_drummer_note_on(int note, int velocity)
{
    const PDInstr *in;
    PDVoice *v;
    int pad, i;
    float vel, tuneSt, h = g_ctrl.humanize;

    if (velocity <= 0) { physical_drummer_note_off(note); return; }
    if (velocity > 127) velocity = 127;

    in = instrument_for(g_program, note, &pad);
    if (!in) return;

    /* closed / pedal hat chokes the open hat */
    if (in->kind == K_HAT_C ||
        (in->kind == K_GEOM_CYM && in->cymg && in->cymg->profile == CYMBAL_PROFILE_HIHAT_CLOSED))
        for (i = 0; i < PD_MAX_VOICES; i++)
            if (g_voices[i].active && g_voices[i].group == 1) voice_choke(&g_voices[i], 0.02f);

    vel = (float)velocity / 127.0f;
    vel = pd_clampf(vel * (1.0f + h * 0.25f * pd_noise()), 0.02f, 1.0f);
    tuneSt = g_ctrl.tune + h * 0.15f * pd_noise();

    /* Ensemble (marching section): one hit becomes several players with
       small timing, tuning, level and pan differences. Copy 0 is the
       anchor hit, on time and in tune; the rest stagger in behind it. */
    {
        float ens = pd_clampf(in->ens, 0.0f, 1.0f);
        if (ens <= 0.02f)
        {
            v = allocate_voice();
            voice_start(v, in, pad, note, vel, tuneSt, 0.0f);
            return;
        }
        {
            int count = 2 + (int)(ens * 14.0f + 0.5f);
            float maxDelayMs = 3.0f + 9.0f * ens;
            int c;
            if (count > 16) count = 16;
            for (c = 0; c < count; c++)
            {
                float vel2 = vel, tune2 = tuneSt, panD = 0.0f;
                uint32_t delay = 0;
                if (c > 0)
                {
                    vel2 = pd_clampf(vel * (1.0f + 0.18f * pd_noise()), 0.02f, 1.0f);
                    tune2 = tuneSt + pd_noise() * 0.35f * ens;
                    panD = pd_noise() * 0.5f * ens;
                    delay = (uint32_t)((0.5f + 0.5f * pd_noise()) * maxDelayMs * 0.001f * g_sr);
                }
                if (delay == 0 || g_pendN >= PD_MAX_PENDING)
                {
                    v = allocate_voice();
                    voice_start(v, in, pad, note, vel2, tune2, panD);
                }
                else
                {
                    PDPending *p = &g_pend[g_pendN++];
                    p->in = in; p->pad = pad; p->note = note;
                    p->vel = vel2; p->tuneSt = tune2; p->panDelta = panD;
                    p->at = g_samplePos + delay;
                }
            }
        }
    }
}

/* Start ensemble copies whose stagger has elapsed (per audio block). */
static void pendings_start(void)
{
    int i = 0;
    while (i < g_pendN)
    {
        if ((int32_t)(g_pend[i].at - g_samplePos) <= 0)
        {
            PDPending p = g_pend[i];
            PDVoice *v;
            g_pend[i] = g_pend[--g_pendN];
            v = allocate_voice();
            voice_start(v, p.in, p.pad, p.note, p.vel, p.tuneSt, p.panDelta);
        }
        else i++;
    }
}

void physical_drummer_note_off(int note)
{
    int i;
    for (i = 0; i < PD_MAX_VOICES; i++)
    {
        PDVoice *v = &g_voices[i];
        if (v->active && v->sustains && v->inNote == note) { envelope_note_off(&v->env); v->sustains = 0; }
    }
    i = 0;
    while (i < g_pendN)
    {
        if (g_pend[i].note == note) g_pend[i] = g_pend[--g_pendN];
        else i++;
    }
}

void physical_drummer_all_off(void)
{
    int i;
    g_pendN = 0;
    for (i = 0; i < PD_MAX_VOICES; i++)
        if (g_voices[i].active) voice_choke(&g_voices[i], 0.03f);
}

void physical_drummer_render(float *outL, float *outR, int frames)
{
    int i, count = 0;
    float send = g_ctrl.reverb;

    pd_zerof(outL, frames);
    pd_zerof(outR, frames);

    pendings_start();
    for (i = 0; i < PD_MAX_VOICES; i++)
    {
        if (!g_voices[i].active) continue;
        voice_render(&g_voices[i], outL, outR, frames);
        if (g_voices[i].active) count++;
    }
    g_voiceCount = count;

    if (send > 0.001f)
        for (i = 0; i < frames; i++)
        {
            float wl, wr;
            reverb_process(&g_reverb, (outL[i] + outR[i]) * 0.5f * send, &wl, &wr);
            outL[i] += wl;
            outR[i] += wr;
        }
    g_samplePos += (uint32_t)frames;
}

int physical_drummer_voices(void) { return g_voiceCount; }

#endif
