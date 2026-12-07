#ifndef PHYSICAL_DRUMMER_H
#define PHYSICAL_DRUMMER_H

#include "pd_geometry.h"

#define PD_MAX_VOICES 64

typedef enum
{
    PD_ROCK_KIT, PD_JAZZ_KIT, PD_BRUSH_KIT,
    PD_LATIN, PD_WOOD, PD_METAL, PD_SALSA, PD_ORCHESTRAL,
    PD_STEEL_DRUM, PD_HANDPAN, PD_TONGUE_DRUM,
    PD_MARIMBA, PD_VIBRAPHONE, PD_TUBULAR_BELLS, PD_GLOCKENSPIEL, PD_XYLOPHONE,
    PD_FOLK,
    PD_PRESET_COUNT
} pd_program;

/* All 0..1 and neutral at 0.5, except tune / transpose (semitones). */
typedef struct
{
    float brightness, decay, hardness, body, body_q, metallic;
    float humanize, reverb, space, width;
    float tune;         /* semitones, pitched sounds             */
    float transpose;    /* semitones, keyboard programs only     */
} physical_drummer_ctrl;

void physical_drummer_init(float sample_rate);
void physical_drummer_set_ctrl(const physical_drummer_ctrl *ctrl);
void physical_drummer_set_program(int program);
void physical_drummer_note_on(int note, int velocity);
void physical_drummer_note_off(int note);
void physical_drummer_all_off(void);
void physical_drummer_render(float *outL, float *outR, int frames);
int  physical_drummer_voices(void);

/* Drum Designer: replace the factory instrument on one pad of a pad program (0..6).
   kind 0 restores the factory sound. The design also answers the General MIDI notes linked to that pad. */
void physical_drummer_design_set(int program, int pad, int kind, float freq,
                                 float p1, float p2, float pan, float level);
/* geometry for a slot whose kind is the geometry drum (K_GEOM = 16): cm, mm, 0..1 values; call before design_set.
   wires (0..1) is the snare / sympathetic buzz layered on top of the membrane. */
void physical_drummer_design_set_geometry(int program, int pad, float width, float height, float depth,
                                          float wall, float tension, float damping, float strike,
                                          float wires, int material, int shape);
/* geometry for a slot whose kind is the physical cymbal (K_GEOM_CYM = 17): call before design_set.
   profile = PDCymProfile, material = PDCymMaterial, diameter cm, thickness mm, bell/wash/strike 0..1. */
void physical_drummer_design_set_cymbal_geometry(int program, int pad, int profile, int material,
                                                 float diameter, float thickness, float bell,
                                                 float wash, float strike);
void physical_drummer_design_clear_all(void);
/* Read one designed slot back (patch capture). Returns 1 if the pad carries
   a design (kind != 0), 0 for the factory instrument; *out is always filled
   (factory: kind 0, gain 1). geo / cym hold the slot's geometry values. */
typedef struct
{
    uint8_t kind;
    float freq, p1, p2, pan, gain;
    float ens;                       /* ensemble amount 0..1 (0 = one player) */
    PDGeometry geo;
    PDCymGeometry cym;
} PDDesignSlot;
void physical_drummer_design_set_ensemble(int program, int pad, float ens);
int  physical_drummer_design_get(int program, int pad, PDDesignSlot *out);

#endif
