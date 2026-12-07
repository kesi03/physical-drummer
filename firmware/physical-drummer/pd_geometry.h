/*
 * pd_geometry.h - physical geometry model for drums and percussion.
 *
 * Instead of hand-tuning freq / t60 / brightness / body Q for every
 * instrument, describe the instrument (size, shape, skin tension, damping,
 * material, where it is struck) and derive the synthesis parameters from it.
 *
 * Units: width / height / depth in cm, wallThickness in mm,
 *        tension / damping / strikePos in 0..1 (strikePos 0.5 = centre).
 *
 * Header-only, like the rest of the engine: the Vibe build compiles one file.
 */
#ifndef PD_GEOMETRY_H
#define PD_GEOMETRY_H

#include "pd_math.h"

typedef enum { SHAPE_CYLINDER = 0, SHAPE_BOX, SHAPE_BELL, SHAPE_BAR, SHAPE_TUBE, SHAPE_COUNT } PDShape;

typedef enum
{
    MATERIAL_MAPLE = 0, MATERIAL_BIRCH, MATERIAL_MAHOGANY, MATERIAL_OAK,
    MATERIAL_STEEL, MATERIAL_BRASS, MATERIAL_ALUMINIUM, MATERIAL_ACRYLIC,
    MATERIAL_COUNT
} PDMaterial;

typedef struct
{
    PDShape shape;
    PDMaterial material;
    float width, height, depth;      /* cm */
    float wallThickness;             /* mm */
    float tension;                   /* 0..1 */
    float damping;                   /* 0..1 */
    float strikePos;                 /* 0..1, 0.5 = centre */
    float wires;                     /* 0..1 snare / sympathetic noise */
} PDGeometry;

/* ---- cymbal geometry ---------------------------------------------------
 *
 * Cymbals are not membranes, so they get their own small physical model:
 * diameter and thickness set the metal scale and the wash, the bell size
 * feeds the ride ping, and the strike position trades stick definition for
 * edge wash. The results are merged into the profile's CymSpec in
 * cymbal_bank.h. Keep CYMBAL_PROFILE order in step with CymbalType there.
 */

typedef enum
{
    CYMBAL_PROFILE_HIHAT_CLOSED = 0, CYMBAL_PROFILE_HIHAT_OPEN,
    CYMBAL_PROFILE_CRASH, CYMBAL_PROFILE_RIDE,
    CYMBAL_PROFILE_SPLASH, CYMBAL_PROFILE_CHINA,
    CYMBAL_PROFILE_COUNT
} PDCymProfile;

typedef enum
{
    CYM_MAT_B20 = 0, CYM_MAT_B8, CYM_MAT_BRASS, CYM_MAT_NICKEL,
    CYM_MAT_COUNT
} PDCymMaterial;

typedef struct
{
    int profile;                     /* PDCymProfile                        */
    int material;                    /* PDCymMaterial                       */
    float diameter;                  /* cm                                  */
    float thickness;                 /* mm                                  */
    float bell;                      /* 0..1 bell size                      */
    float wash;                      /* 0..1 thin/washy -> thick/dry        */
    float strike;                    /* 0..1 bell -> edge                   */
} PDCymGeometry;

typedef struct
{
    float fMul;                      /* scales the oscillator set            */
    float midT60, hiT60;             /* wash and sparkle decay (s)           */
    float brightness, metallic;      /* 0..1.5                               */
    float noise, tick;               /* noise / stick transient              */
    float ping;                      /* bell ping level                      */
} PDCymParams;

typedef struct
{
    float pitchHz;
    float bodyHz;
    float t60;
    float brightness;
    float attack;
    float slap;
    float bodyQ;
    float mode1, mode2, mode3;       /* Hz */
} PDAcousticParams;

/* material: brightness x, body Q x, ring time x, partial stretch (1 = ideal) */
typedef struct { float bright, q, t60, stretch; } PDMaterialSpec;

static const PDMaterialSpec PD_MATERIALS[MATERIAL_COUNT] =
{
    /* maple     */ { 1.00f, 1.0f, 1.00f, 1.00f },
    /* birch     */ { 1.10f, 0.9f, 0.90f, 1.00f },
    /* mahogany  */ { 0.80f, 1.1f, 1.15f, 1.00f },
    /* oak       */ { 0.95f, 1.0f, 0.85f, 1.00f },
    /* steel     */ { 1.50f, 1.8f, 2.00f, 1.08f },
    /* brass     */ { 1.35f, 1.6f, 1.80f, 1.06f },
    /* aluminium */ { 1.40f, 1.5f, 1.50f, 1.05f },
    /* acrylic   */ { 1.20f, 0.7f, 0.80f, 1.00f },
};

static const float PD_SHAPE_RATIOS[SHAPE_COUNT][3] =
{
    /* cylinder */ { 1.00f, 1.59f, 2.14f },
    /* box      */ { 1.00f, 1.90f, 2.80f },
    /* bell     */ { 1.00f, 2.30f, 3.80f },
    /* bar      */ { 1.00f, 2.76f, 5.40f },
    /* tube     */ { 1.00f, 2.05f, 3.10f },
};

/* alloy: brightness x, ring time x, metal character x */
typedef struct { float bright, t60, metal; } PDCymMaterialSpec;

static const PDCymMaterialSpec PD_CYM_MATERIALS[CYM_MAT_COUNT] =
{
    /* B20 bronze     */ { 1.00f, 1.00f, 1.00f },
    /* B8 bronze      */ { 0.95f, 0.88f, 0.95f },
    /* brass          */ { 1.12f, 0.80f, 1.10f },
    /* nickel silver  */ { 1.05f, 0.95f, 1.05f },
};

/* typical starting points: diameter cm, thickness mm, then the factory
   CymSpec values the model scales (kept in step with CYM_SPECS). */
typedef struct
{
    float diameter, thickness;
    float fMul, midT60, hiT60;
    float bright, metal, noise, tick, ping;
} PDCymBase;

static const PDCymBase PD_CYMBAL_BASE[CYMBAL_PROFILE_COUNT] =
{
    /* closed  */ { 35.0f, 1.0f, 1.00f, 0.06f, 0.05f, 0.55f, 0.55f, 0.25f, 0.60f, 0.00f },
    /* open    */ { 35.0f, 1.0f, 1.00f, 0.90f, 0.60f, 0.55f, 0.55f, 0.25f, 0.60f, 0.00f },
    /* crash   */ { 42.0f, 1.2f, 1.20f, 2.60f, 1.80f, 0.55f, 0.55f, 0.30f, 0.70f, 0.00f },
    /* ride    */ { 50.0f, 1.4f, 1.00f, 3.20f, 1.30f, 0.50f, 0.60f, 0.15f, 0.50f, 0.65f },
    /* splash  */ { 25.0f, 0.8f, 1.60f, 1.10f, 0.70f, 0.65f, 0.55f, 0.30f, 0.70f, 0.00f },
    /* china   */ { 45.0f, 1.2f, 0.80f, 1.90f, 1.20f, 0.45f, 0.50f, 0.40f, 0.80f, 0.00f },
};

static float pd_geom_sqrt(float x) { return (float)pd_sqrt_d((double)x); }

/* a copy with every field forced into its sane range */
static PDGeometry pd_geom_clean(const PDGeometry *g)
{
    PDGeometry c = *g;
    if ((int)c.shape < 0 || (int)c.shape >= SHAPE_COUNT) c.shape = SHAPE_CYLINDER;
    if ((int)c.material < 0 || (int)c.material >= MATERIAL_COUNT) c.material = MATERIAL_MAPLE;
    c.width = pd_clampf(c.width, 1.0f, 200.0f);
    c.height = pd_clampf(c.height, 1.0f, 200.0f);
    c.depth = pd_clampf(c.depth, 1.0f, 200.0f);
    c.wallThickness = pd_clampf(c.wallThickness, 0.0f, 30.0f);
    c.tension = pd_clampf(c.tension, 0.0f, 1.0f);
    c.damping = pd_clampf(c.damping, 0.0f, 1.0f);
    c.strikePos = pd_clampf(c.strikePos, 0.0f, 1.0f);
    c.wires = pd_clampf(c.wires, 0.0f, 1.0f);
    return c;
}

static float pd_geom_area(const PDGeometry *g)   { return g->width * g->height; }
static float pd_geom_volume(const PDGeometry *g) { return g->width * g->height * g->depth; }

/* larger drum -> lower, higher tension -> higher */
static float pd_geom_pitch(const PDGeometry *g)
{
    float area = pd_geom_area(g);
    if (area < 1.0f) area = 1.0f;
    return (7000.0f * pd_geom_sqrt(g->tension + 0.05f)) / pd_geom_sqrt(area);
}

/* larger shell -> lower resonance (kept in a range the filters can use) */
static float pd_geom_body_mode(const PDGeometry *g)
{
    float vol = pd_geom_volume(g);
    if (vol < 1.0f) vol = 1.0f;
    return pd_clampf(12000.0f / pd_geom_sqrt(vol), 60.0f, 1200.0f);
}

/* larger rings longer, damping shortens, material scales */
static float pd_geom_decay(const PDGeometry *g)
{
    float avg = (g->width + g->height + g->depth) * (1.0f / 3.0f);
    return (0.10f + avg * 0.02f * (1.0f - g->damping)) * PD_MATERIALS[g->material].t60;
}

/* tighter heads brighter, thick shells darker, metal brighter than wood */
static float pd_geom_brightness(const PDGeometry *g)
{
    return ((0.3f + g->tension) / (1.0f + g->wallThickness * 0.15f)) * PD_MATERIALS[g->material].bright;
}

/* centre hits deeper (0.3), edge hits brighter (1.0) */
static float pd_geom_attack(const PDGeometry *g)
{
    return 0.3f + 0.7f * pd_absf(g->strikePos - 0.5f) * 2.0f;
}

static float pd_geom_slap(const PDGeometry *g) { return g->tension * (1.0f - g->damping); }

static float pd_geom_body_q(const PDGeometry *g)
{
    return (0.5f + (1.0f - g->damping) * 5.0f) * PD_MATERIALS[g->material].q;
}

/* mode frequencies in Hz: the shape's ratios, stretched by the material */
static void pd_geom_modes(const PDGeometry *g, float *m1, float *m2, float *m3)
{
    float f = pd_geom_pitch(g);
    float st = PD_MATERIALS[g->material].stretch;
    const float *r = PD_SHAPE_RATIOS[g->shape];
    *m1 = f * r[0];
    *m2 = f * (1.0f + (r[1] - 1.0f) * st);
    *m3 = f * (1.0f + (r[2] - 1.0f) * st);
}

static void pd_geom_calculate(const PDGeometry *in, PDAcousticParams *p)
{
    PDGeometry g = pd_geom_clean(in);
    p->pitchHz = pd_geom_pitch(&g);
    p->bodyHz = pd_geom_body_mode(&g);
    p->t60 = pd_geom_decay(&g);
    p->brightness = pd_geom_brightness(&g);
    p->attack = pd_geom_attack(&g);
    p->slap = pd_geom_slap(&g);
    p->bodyQ = pd_geom_body_q(&g);
    pd_geom_modes(&g, &p->mode1, &p->mode2, &p->mode3);
}

/* ---- cymbal model ------------------------------------------------------ */

static PDCymGeometry pd_cym_clean(const PDCymGeometry *g)
{
    PDCymGeometry c = *g;
    if (c.profile < 0 || c.profile >= CYMBAL_PROFILE_COUNT) c.profile = CYMBAL_PROFILE_CRASH;
    if (c.material < 0 || c.material >= CYM_MAT_COUNT) c.material = CYM_MAT_B20;
    c.diameter = pd_clampf(c.diameter, 10.0f, 80.0f);
    c.thickness = pd_clampf(c.thickness, 0.3f, 4.0f);
    c.bell = pd_clampf(c.bell, 0.0f, 1.0f);
    c.wash = pd_clampf(c.wash, 0.0f, 1.0f);
    c.strike = pd_clampf(c.strike, 0.0f, 1.0f);
    return c;
}

/* Bigger cymbals are lower and ring longer. Thicker cymbals are a little
   higher and tighter; thin 0..1 wash makes them wider, noisier and longer.
   The bell feeds the ride ping; edge strikes trade ping for wash. */
static void pd_cym_calculate(const PDCymGeometry *in, PDCymParams *p)
{
    PDCymGeometry g = pd_cym_clean(in);
    const PDCymBase *b = &PD_CYMBAL_BASE[g.profile];
    const PDCymMaterialSpec *m = &PD_CYM_MATERIALS[g.material];
    float sizeRel = g.diameter / b->diameter;
    float thickRel = g.thickness / b->thickness;
    float sizeT = sizeRel * pd_geom_sqrt(sizeRel);            /* size^1.5 */
    float washT = 0.55f + 0.90f * g.wash;
    float edge = 0.85f + 0.30f * g.strike;
    float bell = pd_clampf(g.bell + (0.5f - g.strike) * 0.35f, 0.0f, 1.0f);

    p->fMul = b->fMul / sizeRel * (0.92f + 0.16f * thickRel);
    p->midT60 = b->midT60 * sizeT * washT * (1.0f / pd_geom_sqrt(thickRel)) * (0.90f + 0.20f * g.strike);
    p->hiT60 = b->hiT60 * sizeT * washT * (1.0f / thickRel) * (0.90f + 0.20f * g.strike);
    p->brightness = pd_clampf(b->bright * m->bright * (0.75f + 0.30f * thickRel) * edge, 0.05f, 1.5f);
    p->metallic = pd_clampf(b->metal * m->metal * (0.65f + 0.50f * (1.0f - g.wash)) *
                            (0.95f + 0.10f * (1.0f - g.strike)), 0.05f, 1.5f);
    p->noise = pd_clampf(b->noise * (0.45f + 0.90f * g.wash) * (0.70f + 0.50f * g.strike) *
                         (0.80f + 0.20f / thickRel), 0.02f, 1.0f);
    p->tick = pd_clampf(b->tick * (0.70f + 0.40f * thickRel) * (0.80f + 0.40f * (1.0f - g.strike)),
                        0.05f, 1.0f);
    p->ping = pd_clampf(b->ping * m->metal * (0.20f + 1.30f * bell) * (1.0f - 0.40f * g.wash),
                        0.0f, 1.0f);
}

#endif
