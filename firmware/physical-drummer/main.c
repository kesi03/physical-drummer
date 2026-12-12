/*
 * Physical Drummer - Vibe FM firmware
 *
 * Physical-modelling percussion workstation. No samples, no impulse
 * responses: Karplus-Strong skins and woods, modal bars / bells / metals,
 * a cymbal bank, body resonances and a small room.
 *
 * One compilation unit: the DSP lives in the headers next to this file.
 *
 * Two flows (VIBE_PARALLEL_AUDIO):
 *   control flow  vibe_on_event, vibe_on_draw
 *   audio flow    vibe_on_audio  (the only caller of the engine)
 * Notes cross from one to the other through a single-writer ring; the
 * parameter values are 32-bit ints that only the control flow writes.
 */

#include "vibe.h"
#include "vibe_dsp.h"
#include "vibe_gfx.h"

#include "pd_math.h"
#include "envelope.h"
#include "karplus.h"
#include "modal.h"
#include "body_models.h"
#include "cymbal_bank.h"
#include "reverb.h"
#include "physical_drummer.h"
#include "presets.h"
#include "physical_drummer_impl.h"
#include "patch_manager.h"

VIBE_PARALLEL_AUDIO

/* ---- parameters -------------------------------------------------------- */
/* A parameter's id string is for ever (DAW automation hangs on it).
   Add new ones at the end, never reorder. */

enum
{
    P_PROGRAM = 0, P_MASTER,
    P_BRIGHTNESS, P_DECAY, P_HARDNESS, P_METALLIC,
    P_BODY, P_BODY_Q, P_HUMANIZE, P_TUNE,
    P_REVERB, P_SPACE, P_WIDTH,
    P_OCTAVE, P_TRANSPOSE,
    P_DZ_PROG, P_DZ_PAD, P_DZ_KIND, P_DZ_FREQ, P_DZ_P1, P_DZ_P2, P_DZ_PAN, P_DZ_LEVEL, P_DZ_COMMIT,
    P_DZ_W, P_DZ_H, P_DZ_D, P_DZ_WALL, P_DZ_TENSION, P_DZ_DAMP, P_DZ_STRIKE, P_DZ_MATERIAL, P_DZ_SHAPE,
    P_DZ_WIRES,
    P_DZ_CYM_PROFILE, P_DZ_CYM_MATERIAL, P_DZ_CYM_DIAM, P_DZ_CYM_THICK,
    P_DZ_CYM_BELL, P_DZ_CYM_WASH, P_DZ_CYM_STRIKE,
    P_DZ_ENS,
    P_COUNT
};

#define PV(id, name, mn, mx, df, unit) { id, name, mn, mx, df, unit, 0, 0 }
#define PE(id, name, mn, mx, df, unit, steps, choices) { id, name, mn, mx, df, unit, steps, choices }

/* Real choice labels for the discrete Designer parameters, so the
   standard (generic) editor shows combos with names instead of faders
   over raw numbers (steps > 1 makes the host render a dropdown, see
   vibe_editor_control in vibe_on_init). Values must match the enums:
   PDKind, PDMaterial, PDShape, PDCymProfile, PDCymMaterial. */
static const char *const PD_PAD_CHOICES[16] =
{
    "Pad 1", "Pad 2", "Pad 3", "Pad 4", "Pad 5", "Pad 6", "Pad 7", "Pad 8",
    "Pad 9", "Pad 10", "Pad 11", "Pad 12", "Pad 13", "Pad 14", "Pad 15", "Pad 16"
};
static const char *const PD_KIND_CHOICES[18] =
{
    "Factory", "Kick", "Snare", "Clap", "Hi-hat closed", "Hi-hat open", "Cymbal",
    "Drum skin", "Wood", "Metal / bar", "Shaker", "Bar", "Membrane drum",
    "Guiro", "Whistle", "Cuica", "Geometry drum", "Physical cymbal"
};
static const char *const PD_GEO_MATERIAL_CHOICES[8] =
{
    "Maple", "Birch", "Mahogany", "Oak", "Steel", "Brass", "Aluminium", "Acrylic"
};
static const char *const PD_SHAPE_CHOICES[5] =
{
    "Cylinder", "Box", "Bell", "Bar", "Tube"
};
static const char *const PD_CYM_PROFILE_CHOICES[6] =
{
    "Hi-hat closed", "Hi-hat open", "Crash", "Ride", "Splash", "China"
};
static const char *const PD_CYM_MATERIAL_CHOICES[4] =
{
    "B20 bronze", "B8 bronze", "Brass", "Nickel silver"
};

static const vibe_param PARAMS[P_COUNT] =
{
    PE("program",    "Preset",     0, PD_PRESET_COUNT - 1, 0, "", PD_PRESET_COUNT, PD_PROGRAM_NAMES),
    PV("master",     "Master",     0.0f, 1.5f, 0.90f, ""),
    PV("brightness", "Brightness", 0, 1, 0.5f, ""),
    PV("decay",      "Decay",      0, 1, 0.5f, ""),
    PV("hardness",   "Hardness",   0, 1, 0.5f, ""),
    PV("metallic",   "Metallic",   0, 1, 0.5f, ""),
    PV("body",       "Body",       0, 1, 0.5f, ""),
    PV("body_q",     "Body Q",     0, 1, 0.5f, ""),
    PV("humanize",   "Humanize",   0, 1, 0.2f, ""),
    PV("tune",       "Tune",       -12, 12, 0, "st"),
    PV("reverb",     "Reverb",     0, 1, 0.2f, ""),
    PV("space",      "Space",      0, 1, 0.5f, ""),
    PV("width",      "Width",      0, 1, 0.8f, ""),
    PV("octave",     "Octave",     -2, 2, 0, "oct"),
    PV("transpose",  "Transpose",  -12, 12, 0, "st"),
    /* Drum Designer: driven by the Editor page, see editor/index.html.
       Discrete choices are PE (dropdowns with real names in the standard
       editor); continuous values stay PV (knobs/sliders). */
    PE("dz_prog",    "Designer Prog", 0, PD_PRESET_COUNT - 1, 0, "", PD_PRESET_COUNT, PD_PROGRAM_NAMES),
    PE("dz_pad",     "Pad",  0, 15, 0, "", 16, PD_PAD_CHOICES),
    PE("dz_kind",    "Instrument", 0, 17, 12, "", 18, PD_KIND_CHOICES),
    PV("dz_freq",    "Freq",   20, 12000, 440, "Hz"),
    PV("dz_p1",      "P1",   0, 24, 0.5f, ""),
    PV("dz_p2",      "P2",   0, 24, 0, ""),
    PV("dz_pan",     "Pan",  -1, 1, 0, ""),
    PV("dz_level",   "Level", 0.05f, 2, 1, ""),
    PV("dz_commit",  "Designer Commit", 0, 1000000, 0, ""),
    /* geometry drum (kind 16): cm, mm, 0..1 */
    PV("dz_w",       "Geo Width",     1, 200, 30, "cm"),
    PV("dz_h",       "Geo Height",    1, 200, 40, "cm"),
    PV("dz_d",       "Geo Depth",     1, 200, 30, "cm"),
    PV("dz_wall",    "Geo Wall",      0, 30, 8, "mm"),
    PV("dz_tension", "Geo Tension",   0, 1, 0.5f, ""),
    PV("dz_damp",    "Geo Damping",   0, 1, 0.5f, ""),
    PV("dz_strike",  "Geo Strike",    0, 1, 0.5f, ""),
    PE("dz_material","Geo Material",  0, 7, 0, "", 8, PD_GEO_MATERIAL_CHOICES),
    PE("dz_shape",   "Geo Shape",     0, 4, 0, "", 5, PD_SHAPE_CHOICES),
    PV("dz_wires",   "Geo Wires",     0, 1, 0, ""),
    /* physical cymbal (kind 17): profile / alloy, cm, mm, 0..1 */
    PE("dz_cym_profile",  "Cym Profile",   0, 5, 2, "", 6, PD_CYM_PROFILE_CHOICES),
    PE("dz_cym_material", "Cym Material",  0, 3, 0, "", 4, PD_CYM_MATERIAL_CHOICES),
    PV("dz_cym_diam",     "Cym Diameter",  10, 80, 42, "cm"),
    PV("dz_cym_thick",    "Cym Thickness", 0.3f, 4, 1.2f, "mm"),
    PV("dz_cym_bell",     "Cym Bell",      0, 1, 0.5f, ""),
    PV("dz_cym_wash",     "Cym Wash",      0, 1, 0.5f, ""),
    PV("dz_cym_strike",   "Cym Strike",    0, 1, 0.5f, ""),
    PV("dz_ens",          "Ensemble",      0, 1, 0, ""),
};

#define GROUP(tab, card) tab " · " card
static const char *const GROUPS[P_COUNT] =
{
    GROUP("PRESET", "PRESET"), GROUP("OUTPUT", "OUTPUT"),
    GROUP("VOICE", "VOICE"), GROUP("VOICE", "VOICE"),
    GROUP("VOICE", "VOICE"), GROUP("VOICE", "VOICE"),
    GROUP("BODY", "BODY"), GROUP("BODY", "BODY"),
    GROUP("VOICE", "VOICE"), GROUP("BODY", "BODY"),
    GROUP("SPACE", "SPACE"), GROUP("SPACE", "SPACE"), GROUP("SPACE", "SPACE"),
    GROUP("KEYS", "KEYS"), GROUP("KEYS", "KEYS"),
    GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"),
    GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"),
    GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"),
    GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"),
    GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"),
    GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"),
    GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"),
    GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"),
    GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER"), GROUP("DESIGNER", "DESIGNER")
};

static const vibe_card CARDS[] =
{
    { "PRESET",   6, "seventeen factory kits and pitched instruments, pads audition them" },
    { "VOICE",    6, "brightness, decay, strike hardness and metallic ring" },
    { "BODY",     6, "shell and body resonance, humanized strikes and fine tune" },
    { "SPACE",    6, "room size, reverb send, stereo width and master" },
    { "KEYS",     6, "octave and transpose for the pitched keyboard programs" },
    { "OUTPUT",   6, "master level after the room and the soft limiter" },
    { "DESIGNER", 6, "per-pad physical drum and cymbal designs from the Editor" }
};
#define CARD_COUNT ((int)(sizeof CARDS / sizeof CARDS[0]))

/* ---- atomic parameter snapshots and the note ring ----------------------- */
static volatile int g_params[P_COUNT];
static float ui_vals[P_COUNT];
static int applying;

static int aget(const volatile int *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
static void aset(volatile int *p, int v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }
static int scaled(float v) { return (int)(v * 1000.0f + (v >= 0.0f ? 0.5f : -0.5f)); }
static float q1000(int v) { return (float)v * 0.001f; }

typedef struct { int16_t note; int16_t vel; } NoteEv;   /* vel 0 = off, -1 = all off */

#define QN 256
static NoteEv g_q[QN];
static volatile uint32_t g_qw, g_qr;

static void q_push(int note, int vel)
{
    uint32_t w = g_qw;
    if (w - g_qr >= QN) return;             /* full: drop */
    g_q[w & (QN - 1)].note = (int16_t)note;
    g_q[w & (QN - 1)].vel = (int16_t)vel;
    VIBE_RELEASE();
    g_qw = w + 1;
}

/* ---- interface state ---------------------------------------------------- */
enum { UI_PRESETS, UI_VOICE, UI_BODY, UI_SPACE, UI_KEYS, UI_OUTPUT, UI_PADS, UI_N };
static const char *const PAGE_NAMES[UI_N] = { "PRESETS", "VOICE", "BODY", "SPACE", "KEYS", "OUTPUT", "PADS" };
static const char *const F_LABELS[6] = { "VIEW", "PREV", "DEMO", "NEXT", "HELP", "SAVE" };
static int ui_page, help;
static char preset_name[48] = "Rock Kit";   /* display name of the loaded patch (factory or user) */
static int g_patchDirty;                    /* working copy differs from the loaded patch */
static int patch_ready;                     /* set once patch_restore_last() has run */
static int list_top;                        /* first patch (within the category) shown on PRESETS */
static char g_padNames[PD_PRESET_COUNT][PD_PATCH_SLOTS][PD_PAD_NAME_MAX];  /* custom pad titles per program */
static int preset_category;                 /* category selected in the preset browser */
static int preset_browse;                   /* 0 = choose category, 1 = choose patch in it */
static int pad_view;                        /* PADS page sub-view: 0 = instrument, 1 = tweak */
static int last_ui_page = -1;               /* for pad-edit sync/commit on page changes */
static int patch_list_pending;              /* post the patch list to the Editor next draw */
static int pad_list_pending;                /* post the loaded patch's pad designs likewise */
static int file_post_pending;               /* post the export patch bytes (for Editor download) */
static int shift_down;
static char export_name[PD_PATCH_NAME_MAX];

/* Media import/export state machine (driven from vibe_on_draw; the SDK
   answers VIBE_MEDIA_PENDING until its reader/writer thread catches up,
   so both directions retry across draws). */
enum { MEDIA_IDLE, MEDIA_EXPORT_CREATE, MEDIA_EXPORT_APPEND, MEDIA_EXPORT_CLOSE,
       MEDIA_IMPORT_STAT, MEDIA_IMPORT_READ };
static int media_state;
static int media_handle;
static int media_exp_got;        /* export append offset */
static int media_wait;           /* pending attempts at the current step (time-out) */
static int media_tick;           /* draw counter pacing retries */
static int media_add_tried;      /* vibe_media_add(folder pick) already asked this export */
static int media_add_result;     /* 1 = picker asked (await its result), -1 = host cannot ask */
static int media_export_wanted;  /* export parked until a media source arrives */
static int media_close_pending;  /* a close already answered PENDING once */
static int media_done_pending;   /* tell the Editor the media export result */
static int media_done_ok;
static PDPatch media_patch;
static PDPatch post_patch;       /* bytes for the Editor download (independent of media state) */
static uint8_t media_buf[sizeof(PDPatch)];
static int media_total, media_got;
static char media_name[96];
static char media_path[VIBE_MEDIA_PATH];
static char media_wpath[VIBE_MEDIA_PATH];
static char media_pending_path[VIBE_MEDIA_PATH];
static int media_pending_flag;
static uint8_t ed_import_buf[sizeof(PDPatch)];   /* Editor-uploaded patch bytes */
static int ed_import_total, ed_import_got;
static volatile int meter_x1000, voices_x1;
static volatile int demo_cmd, demo_playing;
static volatile int g_pad_hit[16];
static volatile int g_pad_flash[16];     /* MIDI-activity LED flash (draws remaining) */

/* Incoming-note activity for the Editor: which pad (if any) a note plays,
   queued from the event flow and posted from vibe_on_draw. The demo and
   audition hits are sounded in the audio flow, so they use their own
   single-writer (audio) queue drained by the draw flow. */
typedef struct { int8_t pad; int16_t note; uint8_t vel; } MidiFlash;
#define MFQ 64
static MidiFlash g_midi_q[MFQ];
static int g_midi_qw, g_midi_qr;         /* control flow only */
static MidiFlash g_demo_q[MFQ];
static volatile uint32_t g_demo_qw, g_demo_qr;   /* audio writer, draw reader */
static int status_pending;
static char status[192];
static char action_msg[24];

static const char *const HELP[] = {
    "KEYS / MIDI", "play the kit, or the keyboard programs as pitched instruments",
    "PADS", "play pads · on the PADS page they select a pad to edit",
    "K1 - K6", "PRESETS VOICE BODY SPACE KEYS OUTPUT",
    "ENC 1 - 4", "the four values on the open page",
    "ENC A / B", "change page / step through patches in the category",
    "DATA (PRESETS)", "turn for category, then patch; ENTER opens, then VOICE",
    "DATA + ENTER", "FOCUS: DATA walks the controls, ENTER edits",
    "F1 / F6", "next view / save patch · SHIFT+F6 exports a .pd file",
    "F2 / F4", "previous / next category or patch",
    "F3 / PLAY", "start or stop the built-in drum groove",
    "F5 / HOME", "this overview; HOME again closes it",
    "RETURN", "back to the PRESETS start page",
    "REC / STOP", "panic: all notes off, demo stopped",
    "TOUCH", "tap a tab; tap a preset row to choose",
    "EDITOR", "all parameters, cards, the patch library and the pad designers"
};
#define HELP_PAIRS ((int)(sizeof HELP / sizeof HELP[0]) / 2)

static void append_text(char *dst, int *n, const char *s)
{
    while (*s && *n < 180) dst[(*n)++] = *s++;
    dst[*n] = 0;
}

static void append_number(char *dst, int *n, int v)
{
    char tmp[16];
    int i = 0, neg = v < 0;
    unsigned int x = neg ? (unsigned int)(-v) : (unsigned int)v;
    if (x == 0) tmp[i++] = '0';
    while (x) { tmp[i++] = (char)('0' + x % 10); x /= 10; }
    if (neg) tmp[i++] = '-';
    while (i > 0) dst[(*n)++] = tmp[--i];
    dst[*n] = 0;
}

static void action_set(const char *s)
{
    int i = 0;
    while (s && *s && i < 23) action_msg[i++] = *s++;
    action_msg[i] = 0;
}

static int page_param(int page, int slot)
{
    if (page == UI_PADS) {
        static const int pids[2][4] = {
            { P_DZ_PAD, P_DZ_KIND, P_DZ_FREQ, P_DZ_ENS },
            { P_DZ_P1, P_DZ_P2, P_DZ_PAN, P_DZ_LEVEL }
        };
        if (slot < 0 || slot > 3) return P_PROGRAM;
        return pids[pad_view][slot];
    }
    static const int ids[UI_N][4] = {
        { P_PROGRAM, P_TUNE, P_HUMANIZE, P_WIDTH },
        { P_BRIGHTNESS, P_DECAY, P_HARDNESS, P_METALLIC },
        { P_BODY, P_BODY_Q, P_TUNE, P_HUMANIZE },
        { P_REVERB, P_SPACE, P_WIDTH, P_MASTER },
        { P_OCTAVE, P_TRANSPOSE, P_TUNE, P_HUMANIZE },
        { P_MASTER, P_REVERB, P_SPACE, P_WIDTH }
    };
    if (page < 0 || page >= UI_N || slot < 0 || slot > 3) return P_PROGRAM;
    return ids[page][slot];
}

static float param_step(int id)
{
    if (PARAMS[id].steps > 1) return 1.0f;
    if (id == P_OCTAVE || id == P_TRANSPOSE || id == P_TUNE) return 1.0f;
    if (id == P_MASTER || id == P_WIDTH) return 0.02f;
    return 0.01f;
}

static void format_value(int id, char *buf)
{
    float v = ui_vals[id];
    if (PARAMS[id].steps > 1) {
        int k = (int)(v - PARAMS[id].min + 0.5f);
        if (PARAMS[id].choices && k >= 0 && k < PARAMS[id].steps) {
            int i = 0;
            const char *s = PARAMS[id].choices[k];
            while (*s && i < 19) buf[i++] = *s++;
            buf[i] = 0;
            return;
        }
        vg_itoa((int)(v + (v >= 0.0f ? 0.5f : -0.5f)), buf);
        return;
    }
    if (id == P_OCTAVE || id == P_TRANSPOSE || id == P_TUNE) {
        vg_itoa((int)(v + (v >= 0.0f ? 0.5f : -0.5f)), buf);
        return;
    }
    vg_ftoa(v, 2, buf);
}

/* set_param and the patch loader call each other, so set_param comes first.
   Selecting a program from outside (Editor, DAW automation) loads that
   factory patch; internal patch loads run under `applying` and set the
   program parameter directly without re-entering here. */
static void set_param(int id, float v);
static int program_slot(void);
static void apply_design(void);
static void patch_load_index(int index);
static void patch_mark_dirty(void);
static void pad_edit_commit(void);
static void pad_edit_sync(void);

static void preset_name_set(const char *s)
{
    int i = 0;
    while (s && s[i] && i < (int)sizeof preset_name - 1) { preset_name[i] = s[i]; i++; }
    preset_name[i] = 0;
    if (i == 0) preset_name_set("Rock Kit");
}

/* Designer staging parameters (dz_prog .. dz_cym_strike): writing them
   alone changes nothing audible until dz_commit, so they never dirty
   the patch - a commit does (apply_design). */
static int dz_is_staging(int id)
{
    return id >= P_DZ_PROG && id <= P_DZ_ENS && id != P_DZ_COMMIT;
}

static void set_param(int id, float v)
{
    int old, changed, padSyncAfter = 0;
    if (id < 0 || id >= P_COUNT) return;
    v = pd_clampf(v, PARAMS[id].min, PARAMS[id].max);
    if (PARAMS[id].steps > 1) {
        int k = (int)(v - PARAMS[id].min + 0.5f);
        if (k < 0) k = 0;
        if (k >= PARAMS[id].steps) k = PARAMS[id].steps - 1;
        v = PARAMS[id].min + (float)k;
    }
    if (!applying && id == P_PROGRAM) {
        patch_load_index((int)(v + 0.5f));
        return;
    }
    /* On the PADS page, changing the pad commits the previous pad's edits
       first, then (below) syncs the staging from the new pad. */
    if (!applying && id == P_DZ_PAD && ui_page == UI_PADS) {
        int np = (int)(v + 0.5f);
        int op = (int)(q1000(aget(&g_params[P_DZ_PAD])) + 0.5f);
        if (np < 0) np = 0;
        if (np > 15) np = 15;
        if (np != op) {
            pad_edit_commit();
            padSyncAfter = 1;
        }
    }
    old = aget(&g_params[id]);
    changed = scaled(v) != old;
    ui_vals[id] = v;
    aset(&g_params[id], scaled(v));
    vibe_param_set(id, v);

    if (!applying && (id == P_OCTAVE || id == P_TRANSPOSE) && changed)
        q_push(0, -1);
    if (id == P_DZ_COMMIT && !applying)
        apply_design();
    else if (!applying && changed && !dz_is_staging(id))
        patch_mark_dirty();
    if (id == P_PROGRAM)
        status_pending = 1;
    if (padSyncAfter)
        pad_edit_sync();
}

static void nudge(int id, float d)
{
    set_param(id, ui_vals[id] + d * param_step(id));
}

static int program_slot(void)
{
    int slot = (int)(q1000(aget(&g_params[P_PROGRAM])) + 0.5f);
    if (slot < 0) slot = 0;
    if (slot >= PD_PRESET_COUNT) slot = PD_PRESET_COUNT - 1;
    return slot;
}

/* Move the category selection in the preset browser (wrap around). */
static void browse_category(int d)
{
    preset_category = (preset_category + d) % PD_CAT_COUNT;
    if (preset_category < 0) preset_category += PD_CAT_COUNT;
    list_top = 0;
    action_set(patch_category_name(preset_category));
}

/* Step to the previous/next patch within a category (the browser's
   category on the PRESETS page, the loaded patch's category elsewhere).
   If the loaded patch is not in that category, step to its first/last. */
static void step_program(int d)
{
    int cat, count, cur, pos, nth, i;
    if (d == 0) return;
    cur = patch_current_index();
    if (ui_page == UI_PRESETS && preset_browse) cat = preset_category;
    else if (cur >= 0) cat = patch_category_of(cur);
    else cat = preset_category;
    if (cat < 0 || cat >= PD_CAT_COUNT) cat = PD_CAT_DRUMS;
    count = patch_category_count(cat);
    if (count <= 0) return;
    pos = -1;
    for (i = 0; i < count; i++)
        if (patch_index_in_category(cat, i) == cur) { pos = i; break; }
    if (pos < 0) nth = d > 0 ? 0 : count - 1;
    else {
        nth = (pos + d) % count;
        if (nth < 0) nth += count;
    }
    patch_load_index(patch_index_in_category(cat, nth));
}

/* Prev/next controls: on the PADS page they switch the edit sub-view,
   elsewhere they browse categories/patches as before. */
static void prev_next(int d)
{
    if (ui_page == UI_PADS) {
        pad_view ^= 1;
        action_set(pad_view ? "PAD TWEAK" : "PAD INSTRUMENT");
        status_pending = 1;
        return;
    }
    if (ui_page == UI_PRESETS && !preset_browse) browse_category(d);
    else step_program(d);
}

/* Drum Designer: the Editor writes the dz_* values for one pad, then bumps dz_commit.
   This runs in the control flow, in event order, so a burst of commits is never lost. */
static void apply_design(void)
{
    int prog = (int)(q1000(aget(&g_params[P_DZ_PROG])) + (q1000(aget(&g_params[P_DZ_PROG])) >= 0.0f ? 0.5f : -0.5f));
    int pad = (int)(q1000(aget(&g_params[P_DZ_PAD])) + 0.5f);
    int kind = (int)(q1000(aget(&g_params[P_DZ_KIND])) + 0.5f);

    if (kind == K_GEOM)
        physical_drummer_design_set_geometry(prog, pad,
            q1000(aget(&g_params[P_DZ_W])), q1000(aget(&g_params[P_DZ_H])), q1000(aget(&g_params[P_DZ_D])),
            q1000(aget(&g_params[P_DZ_WALL])), q1000(aget(&g_params[P_DZ_TENSION])), q1000(aget(&g_params[P_DZ_DAMP])),
            q1000(aget(&g_params[P_DZ_STRIKE])), q1000(aget(&g_params[P_DZ_WIRES])),
            (int)(q1000(aget(&g_params[P_DZ_MATERIAL])) + 0.5f),
            (int)(q1000(aget(&g_params[P_DZ_SHAPE])) + 0.5f));
    else if (kind == K_GEOM_CYM)
        physical_drummer_design_set_cymbal_geometry(prog, pad,
            (int)(q1000(aget(&g_params[P_DZ_CYM_PROFILE])) + 0.5f),
            (int)(q1000(aget(&g_params[P_DZ_CYM_MATERIAL])) + 0.5f),
            q1000(aget(&g_params[P_DZ_CYM_DIAM])), q1000(aget(&g_params[P_DZ_CYM_THICK])),
            q1000(aget(&g_params[P_DZ_CYM_BELL])), q1000(aget(&g_params[P_DZ_CYM_WASH])),
            q1000(aget(&g_params[P_DZ_CYM_STRIKE])));

    physical_drummer_design_set_ensemble(prog, pad, q1000(aget(&g_params[P_DZ_ENS])));
    physical_drummer_design_set(prog, pad, kind,
                                q1000(aget(&g_params[P_DZ_FREQ])),
                                q1000(aget(&g_params[P_DZ_P1])), q1000(aget(&g_params[P_DZ_P2])),
                                q1000(aget(&g_params[P_DZ_PAN])), q1000(aget(&g_params[P_DZ_LEVEL])));
    patch_mark_dirty();
}

/* ---- device pad designer (PADS page) --------------------------------------
 * The dz_* staging parameters are the editing surface: sync loads them from
 * the selected pad's current design (or its factory instrument), edits
 * change only staging, and commit (dz_commit) applies them to the engine
 * slot. Committing happens when the pad changes, when leaving the page,
 * and before a patch load/save/export captures the slots - so device edits
 * are never silently lost, and geometry/cymbal values set in the Editor
 * survive device edits (they are synced into staging, not defaulted). */
static int dz_commit_counter;

static int pad_edit_is_dirty(void)
{
    int prog = (int)(q1000(aget(&g_params[P_DZ_PROG])) + 0.5f);
    int pad = (int)(q1000(aget(&g_params[P_DZ_PAD])) + 0.5f);
    PDDesignSlot ds;
    int designed, kind;
    float freq, p1, p2, pan, gain, ens;
    if (prog < 0 || prog >= PD_PRESET_COUNT || pad < 0 || pad > 15) return 0;
    designed = physical_drummer_design_get(prog, pad, &ds);
    if (designed) {
        kind = ds.kind; freq = ds.freq; p1 = ds.p1; p2 = ds.p2; pan = ds.pan; gain = ds.gain; ens = ds.ens;
    } else {
        int tmp = -1;
        const PDInstr *eff = instrument_for(prog, PD_PAD_NOTE_BASE + pad, &tmp);
        if (!eff) return 0;
        kind = eff->kind; freq = eff->freq; p1 = eff->p1; p2 = eff->p2; pan = eff->pan;
        gain = eff->gain > 0.0f ? eff->gain : 1.0f; ens = 0.0f;
    }
    if ((int)(q1000(aget(&g_params[P_DZ_KIND])) + 0.5f) != kind) return 1;
    if (aget(&g_params[P_DZ_FREQ]) != scaled(freq)) return 1;
    if (aget(&g_params[P_DZ_P1]) != scaled(p1)) return 1;
    if (aget(&g_params[P_DZ_P2]) != scaled(p2)) return 1;
    if (aget(&g_params[P_DZ_PAN]) != scaled(pan)) return 1;
    if (aget(&g_params[P_DZ_LEVEL]) != scaled(gain)) return 1;
    if (aget(&g_params[P_DZ_ENS]) != scaled(ens)) return 1;
    if (kind == K_GEOM && designed) {
        if (aget(&g_params[P_DZ_W]) != scaled(ds.geo.width)) return 1;
        if (aget(&g_params[P_DZ_H]) != scaled(ds.geo.height)) return 1;
        if (aget(&g_params[P_DZ_D]) != scaled(ds.geo.depth)) return 1;
        if (aget(&g_params[P_DZ_WALL]) != scaled(ds.geo.wallThickness)) return 1;
        if (aget(&g_params[P_DZ_TENSION]) != scaled(ds.geo.tension)) return 1;
        if (aget(&g_params[P_DZ_DAMP]) != scaled(ds.geo.damping)) return 1;
        if (aget(&g_params[P_DZ_STRIKE]) != scaled(ds.geo.strikePos)) return 1;
        if (aget(&g_params[P_DZ_WIRES]) != scaled(ds.geo.wires)) return 1;
        if ((int)(q1000(aget(&g_params[P_DZ_MATERIAL])) + 0.5f) != (int)ds.geo.material) return 1;
        if ((int)(q1000(aget(&g_params[P_DZ_SHAPE])) + 0.5f) != (int)ds.geo.shape) return 1;
    }
    if (kind == K_GEOM_CYM && designed) {
        if ((int)(q1000(aget(&g_params[P_DZ_CYM_PROFILE])) + 0.5f) != ds.cym.profile) return 1;
        if ((int)(q1000(aget(&g_params[P_DZ_CYM_MATERIAL])) + 0.5f) != ds.cym.material) return 1;
        if (aget(&g_params[P_DZ_CYM_DIAM]) != scaled(ds.cym.diameter)) return 1;
        if (aget(&g_params[P_DZ_CYM_THICK]) != scaled(ds.cym.thickness)) return 1;
        if (aget(&g_params[P_DZ_CYM_BELL]) != scaled(ds.cym.bell)) return 1;
        if (aget(&g_params[P_DZ_CYM_WASH]) != scaled(ds.cym.wash)) return 1;
        if (aget(&g_params[P_DZ_CYM_STRIKE]) != scaled(ds.cym.strike)) return 1;
    }
    return 0;
}

static void pad_edit_commit(void)
{
    if (!patch_ready) return;
    if (!pad_edit_is_dirty()) return;
    dz_commit_counter = (dz_commit_counter % 999999) + 1;
    set_param(P_DZ_COMMIT, (float)dz_commit_counter);
}

static void pad_edit_sync(void)
{
    int prog = program_slot();
    int pad = (int)(q1000(aget(&g_params[P_DZ_PAD])) + 0.5f);
    PDDesignSlot ds;
    int designed, tmp;
    const PDInstr *eff;
    if (pad < 0) pad = 0;
    if (pad > 15) pad = 15;
    designed = physical_drummer_design_get(prog, pad, &ds);
    eff = instrument_for(prog, PD_PAD_NOTE_BASE + pad, &tmp);
    applying = 1;
    set_param(P_DZ_PROG, (float)prog);
    set_param(P_DZ_PAD, (float)pad);
    if (designed) {
        set_param(P_DZ_KIND, (float)ds.kind);
        set_param(P_DZ_FREQ, ds.freq);
        set_param(P_DZ_P1, ds.p1);
        set_param(P_DZ_P2, ds.p2);
        set_param(P_DZ_PAN, ds.pan);
        set_param(P_DZ_LEVEL, ds.gain);
        set_param(P_DZ_ENS, ds.ens);
        if (ds.kind == K_GEOM) {
            set_param(P_DZ_W, ds.geo.width);
            set_param(P_DZ_H, ds.geo.height);
            set_param(P_DZ_D, ds.geo.depth);
            set_param(P_DZ_WALL, ds.geo.wallThickness);
            set_param(P_DZ_TENSION, ds.geo.tension);
            set_param(P_DZ_DAMP, ds.geo.damping);
            set_param(P_DZ_STRIKE, ds.geo.strikePos);
            set_param(P_DZ_WIRES, ds.geo.wires);
            set_param(P_DZ_MATERIAL, (float)ds.geo.material);
            set_param(P_DZ_SHAPE, (float)ds.geo.shape);
        } else if (ds.kind == K_GEOM_CYM) {
            set_param(P_DZ_CYM_PROFILE, (float)ds.cym.profile);
            set_param(P_DZ_CYM_MATERIAL, (float)ds.cym.material);
            set_param(P_DZ_CYM_DIAM, ds.cym.diameter);
            set_param(P_DZ_CYM_THICK, ds.cym.thickness);
            set_param(P_DZ_CYM_BELL, ds.cym.bell);
            set_param(P_DZ_CYM_WASH, ds.cym.wash);
            set_param(P_DZ_CYM_STRIKE, ds.cym.strike);
        }
    } else if (eff) {
        set_param(P_DZ_KIND, (float)eff->kind);
        set_param(P_DZ_FREQ, eff->freq);
        set_param(P_DZ_P1, eff->p1);
        set_param(P_DZ_P2, eff->p2);
        set_param(P_DZ_PAN, eff->pan);
        set_param(P_DZ_LEVEL, eff->gain > 0.0f ? eff->gain : 1.0f);
        set_param(P_DZ_ENS, 0.0f);
    }
    applying = 0;
}

/* ---- legacy working-state autosave ---------------------------------------
 * "physical-drummer-state" (all parameters as x1000 ints) predates named
 * patches. It is still written on every save/autosave and overlaid at
 * start-up after the current patch is loaded, so a state saved by an
 * older firmware - or edits to a factory patch saved by the host -
 * comes back exactly. patch_restore_last() reconciles the two and
 * derives the dirty flag from the difference. */
static void store_state(void)
{
    int32_t buf[P_COUNT];
    int i;
    for (i = 0; i < P_COUNT; i++) buf[i] = (int32_t)aget(&g_params[i]);
    vibe_store_write("physical-drummer-state", buf, (int)sizeof buf);
}

static int load_state(void)
{
    int32_t buf[P_COUNT];
    int n = vibe_store_read("physical-drummer-state", buf, (int)sizeof buf);
    int count = n / (int)sizeof(int32_t);
    int i;
    if (n <= 0 || count > P_COUNT) return 0;
    for (i = 0; i < count; i++) {
        float v = (float)buf[i] * 0.001f;
        if (v < PARAMS[i].min - 0.001f || v > PARAMS[i].max + 0.001f) return 0;
    }
    applying = 1;
    for (i = 0; i < count; i++) {
        float v = (float)buf[i] * 0.001f;
        v = pd_clampf(v, PARAMS[i].min, PARAMS[i].max);
        if (PARAMS[i].steps > 1) {
            int k = (int)(v - PARAMS[i].min + 0.5f);
            if (k < 0) k = 0;
            if (k >= PARAMS[i].steps) k = PARAMS[i].steps - 1;
            v = PARAMS[i].min + (float)k;
        }
        ui_vals[i] = v;
        aset(&g_params[i], scaled(v));
        vibe_param_set(i, v);
    }
    applying = 0;
    if (aget(&g_params[P_DZ_COMMIT]) > 0)
        apply_design();
    status_pending = 1;
    return 1;
}

/* ---- patches ---------------------------------------------------------------
 * The manager (patch_manager.c) owns the library and the files; this is
 * the glue between a PDPatch and the live parameters / engine slots. */
static void patch_mark_dirty(void)
{
    if (!patch_ready) return;
    if (!g_patchDirty) {
        g_patchDirty = 1;
        status_pending = 1;
        patch_list_pending = 1;
    }
}

static void patch_capture(PDPatch *p, const char *name)
{
    int pad;
    pd_zero(p, (int)sizeof *p);
    p->magic = PD_PATCH_MAGIC;
    p->version = PD_PATCH_VERSION;
    p->program = program_slot();
    /* a copy/new patch starts in the loaded patch's category (a factory
       patch's category is its program's) */
    {
        int cur = patch_current_index();
        p->category = cur >= 0 ? patch_category_of(cur) : patch_factory_category(p->program);
    }
    patch_sanitize_name(p->name, PD_PATCH_NAME_MAX,
                        name ? name : preset_name, PD_PROGRAM_NAMES[p->program]);
    p->ctrl[0]  = ui_vals[P_BRIGHTNESS];
    p->ctrl[1]  = ui_vals[P_DECAY];
    p->ctrl[2]  = ui_vals[P_HARDNESS];
    p->ctrl[3]  = ui_vals[P_BODY];
    p->ctrl[4]  = ui_vals[P_BODY_Q];
    p->ctrl[5]  = ui_vals[P_METALLIC];
    p->ctrl[6]  = ui_vals[P_HUMANIZE];
    p->ctrl[7]  = ui_vals[P_REVERB];
    p->ctrl[8]  = ui_vals[P_SPACE];
    p->ctrl[9]  = ui_vals[P_WIDTH];
    p->ctrl[10] = ui_vals[P_TUNE];
    p->ctrl[11] = ui_vals[P_TRANSPOSE];
    p->master = ui_vals[P_MASTER];
    p->octave = ui_vals[P_OCTAVE];
    for (pad = 0; pad < PD_PATCH_SLOTS; pad++)
    {
        int i;
        for (i = 0; i < PD_PAD_NAME_MAX; i++) p->padNames[pad][i] = g_padNames[p->program][pad][i];
    }
    for (pad = 0; pad < PD_PATCH_SLOTS; pad++)
    {
        PDDesignSlot ds;
        physical_drummer_design_get(p->program, pad, &ds);
        p->slots[pad].kind = ds.kind;
        /* a cleared slot keeps its old values in the engine; the file
           stores the canonical factory zeros (manager cleans to match) */
        p->slots[pad].freq = ds.kind ? ds.freq : 0.0f;
        p->slots[pad].p1 = ds.kind ? ds.p1 : 0.0f;
        p->slots[pad].p2 = ds.kind ? ds.p2 : 0.0f;
        p->slots[pad].pan = ds.kind ? ds.pan : 0.0f;
        p->slots[pad].gain = ds.gain;
        p->ens[pad] = ds.kind ? ds.ens : 0.0f;
        if (ds.kind == K_GEOM) p->geo[pad] = pd_geom_clean(&ds.geo);
        if (ds.kind == K_GEOM_CYM) p->cym[pad] = pd_cym_clean(&ds.cym);
    }
}

static void patch_apply_data(const PDPatch *p)
{
    int prog = p->program, pad;
    if (prog < 0) prog = 0;
    if (prog >= PD_PRESET_COUNT) prog = PD_PRESET_COUNT - 1;

    applying = 1;
    set_param(P_PROGRAM, (float)prog);
    set_param(P_BRIGHTNESS, p->ctrl[0]);
    set_param(P_DECAY, p->ctrl[1]);
    set_param(P_HARDNESS, p->ctrl[2]);
    set_param(P_BODY, p->ctrl[3]);
    set_param(P_BODY_Q, p->ctrl[4]);
    set_param(P_METALLIC, p->ctrl[5]);
    set_param(P_HUMANIZE, p->ctrl[6]);
    set_param(P_REVERB, p->ctrl[7]);
    set_param(P_SPACE, p->ctrl[8]);
    set_param(P_WIDTH, p->ctrl[9]);
    set_param(P_TUNE, p->ctrl[10]);
    set_param(P_TRANSPOSE, p->ctrl[11]);
    set_param(P_MASTER, p->master);
    set_param(P_OCTAVE, p->octave);
    applying = 0;

    /* every pad of the base program is replaced wholesale: a kind-0
       slot restores the factory instrument on that pad */
    for (pad = 0; pad < PD_PATCH_SLOTS; pad++)
    {
        const PDStoredInstr *s = &p->slots[pad];
        if (s->kind == K_GEOM)
            physical_drummer_design_set_geometry(prog, pad,
                p->geo[pad].width, p->geo[pad].height, p->geo[pad].depth,
                p->geo[pad].wallThickness, p->geo[pad].tension, p->geo[pad].damping,
                p->geo[pad].strikePos, p->geo[pad].wires,
                (int)p->geo[pad].material, (int)p->geo[pad].shape);
        else if (s->kind == K_GEOM_CYM)
            physical_drummer_design_set_cymbal_geometry(prog, pad,
                p->cym[pad].profile, p->cym[pad].material,
                p->cym[pad].diameter, p->cym[pad].thickness,
                p->cym[pad].bell, p->cym[pad].wash, p->cym[pad].strike);
        physical_drummer_design_set_ensemble(prog, pad, s->kind ? p->ens[pad] : 0.0f);
        physical_drummer_design_set(prog, pad, s->kind, s->freq, s->p1, s->p2, s->pan, s->gain);
    }
    for (pad = 0; pad < PD_PATCH_SLOTS; pad++)
    {
        int i;
        for (i = 0; i < PD_PAD_NAME_MAX; i++) g_padNames[prog][pad][i] = p->padNames[pad][i];
    }
    preset_name_set(p->name);
    pad_list_pending = 1;   /* the Editor's pads/dialogs must follow this patch, not its factory base */
}

/* list_top is a position within preset_category's filtered list. */
static void list_ensure_visible(int idx)
{
    int cat, count, pos, i;
    if (idx < 0) return;
    cat = patch_category_of(idx);
    if (cat < 0) return;
    count = patch_category_count(cat);
    pos = -1;
    for (i = 0; i < count; i++)
        if (patch_index_in_category(cat, i) == idx) { pos = i; break; }
    if (pos < 0) { list_top = 0; return; }
    if (pos < list_top || pos >= list_top + 18) {
        list_top = pos - (pos % 9);
        if (list_top + 18 > count) list_top = count > 18 ? count - 18 : 0;
        if (pos < list_top) list_top = pos;
    }
}

static void patch_load_index(int index)
{
    PDPatch p;
    if (index < 0 || index >= patch_count()) return;
    if (ui_page == UI_PADS) pad_edit_commit();   /* apply pending pad edits to the old patch first */
    if (patch_read(index, &p) != 0) {
        if (index != 0) patch_load_index(0);      /* corrupt/unreadable: Rock Kit */
        return;
    }
    patch_apply_data(&p);
    patch_set_current(index);
    preset_name_set(patch_name_of(index));
    preset_category = patch_category_of(index);
    g_patchDirty = 0;
    list_ensure_visible(index);
    if (ui_page == UI_PADS) pad_edit_sync();
    status_pending = 1;
    patch_list_pending = 1;
}

/* Tolerance: the legacy autosave quantises to 0.001, the patch file
   holds the live floats, so "the same value" can differ by an ulp
   depending on which path it arrived by. */
static int f_eq(float a, float b, float tol) { return pd_absf(a - b) <= tol; }

static int patch_content_equal(const PDPatch *a, const PDPatch *b)
{
    int i;
    if (a->program != b->program || a->category != b->category ||
        !f_eq(a->master, b->master, 0.0015f) || a->octave != b->octave) return 0;
    for (i = 0; i < 12; i++) if (!f_eq(a->ctrl[i], b->ctrl[i], 0.0015f)) return 0;
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        if (a->slots[i].kind != b->slots[i].kind || !f_eq(a->slots[i].freq, b->slots[i].freq, 0.01f) ||
            !f_eq(a->slots[i].p1, b->slots[i].p1, 0.0015f) || !f_eq(a->slots[i].p2, b->slots[i].p2, 0.0015f) ||
            !f_eq(a->slots[i].pan, b->slots[i].pan, 0.0015f) || !f_eq(a->slots[i].gain, b->slots[i].gain, 0.0015f)) return 0;
        if ((int)a->geo[i].shape != (int)b->geo[i].shape || (int)a->geo[i].material != (int)b->geo[i].material ||
            !f_eq(a->geo[i].width, b->geo[i].width, 0.0015f) || !f_eq(a->geo[i].height, b->geo[i].height, 0.0015f) ||
            !f_eq(a->geo[i].depth, b->geo[i].depth, 0.0015f) || !f_eq(a->geo[i].wallThickness, b->geo[i].wallThickness, 0.0015f) ||
            !f_eq(a->geo[i].tension, b->geo[i].tension, 0.0015f) || !f_eq(a->geo[i].damping, b->geo[i].damping, 0.0015f) ||
            !f_eq(a->geo[i].strikePos, b->geo[i].strikePos, 0.0015f) || !f_eq(a->geo[i].wires, b->geo[i].wires, 0.0015f)) return 0;
        if (a->cym[i].profile != b->cym[i].profile || a->cym[i].material != b->cym[i].material ||
            !f_eq(a->cym[i].diameter, b->cym[i].diameter, 0.0015f) || !f_eq(a->cym[i].thickness, b->cym[i].thickness, 0.0015f) ||
            !f_eq(a->cym[i].bell, b->cym[i].bell, 0.0015f) || !f_eq(a->cym[i].wash, b->cym[i].wash, 0.0015f) ||
            !f_eq(a->cym[i].strike, b->cym[i].strike, 0.0015f)) return 0;
    }
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        int j;
        if (!f_eq(a->ens[i], b->ens[i], 0.0015f)) return 0;
        for (j = 0; j < PD_PAD_NAME_MAX; j++)
            if (a->padNames[i][j] != b->padNames[i][j]) return 0;
    }
    return 1;
}

/* Start-up, per the spec: scan the library, read meta/current_patch.txt,
 * restore that patch, fall back to the Rock Kit. The legacy autosave is
 * then overlaid when present (see load_state) and becomes the current
 * factory patch when there is no reference file yet (first run after
 * the update); dirty = the working copy differs from the patch. */
static void patch_restore_last(void)
{
    PDPatch base;
    int idx = patch_last_index(), hadRef = 0;

    if (idx >= 0 && patch_read(idx, &base) == 0) {
        patch_apply_data(&base);
        patch_set_current(idx);
        hadRef = 1;
    } else {
        patch_read(0, &base);
        patch_apply_data(&base);
        patch_set_current(0);
        idx = 0;
    }
    preset_name_set(base.name);

    if (load_state()) {
        int progNow = program_slot();
        if (!hadRef || progNow != base.program) {
            patch_read(progNow, &base);
            patch_set_current(progNow);
            preset_name_set(base.name);
        }
        {
            PDPatch work;
            patch_capture(&work, base.name);
            g_patchDirty = !patch_content_equal(&work, &base);
        }
    } else {
        g_patchDirty = 0;
    }
    patch_ready = 1;
    preset_category = patch_category_of(patch_current_index());
    if (preset_category < 0) preset_category = PD_CAT_DRUMS;
    list_ensure_visible(patch_current_index());
    status_pending = 1;
    patch_list_pending = 1;
}

/* Save the working patch.
 * autosave (VIBE_EV_SAVE): a user patch is overwritten when dirty; a
 *   clean factory patch just refreshes the legacy autosave, a dirty one
 *   saves as a copy (once - it then is the current user patch).
 * Explicit save (F6, Editor SAVE): a factory patch always saves as a
 *   "<name> Copy" user patch, which becomes current. */
static int patch_save_current(int autosave)
{
    int cur;
    if (ui_page == UI_PADS) pad_edit_commit();
    cur = patch_current_index();
    if (cur >= 0 && patch_is_user(cur)) {
        int saved = 0;
        if (g_patchDirty || !autosave) {
            PDPatch p, old;
            patch_capture(&p, NULL);
            if (patch_read(cur, &old) == 0) {
                int i;
                for (i = 0; i < 16; i++) p.uuid[i] = old.uuid[i];
            }
            if (patch_write(cur, &p) == 0) {
                g_patchDirty = 0;
                preset_name_set(patch_name_of(cur));
                saved = 1;
            }
        }
        store_state();
        action_set("SAVED");
        status_pending = 1;
        patch_list_pending = 1;
        return saved;
    }

    if (cur < 0) cur = 0;
    if (autosave && !g_patchDirty) {
        store_state();
        return 0;
    }
    {
        PDPatch p;
        char nm[PD_PATCH_NAME_MAX];
        int ni;
        patch_capture(&p, NULL);
        patch_unique_copy_name(PD_PROGRAM_NAMES[program_slot()], nm, (int)sizeof nm);
        patch_sanitize_name(p.name, PD_PATCH_NAME_MAX, nm, PD_PROGRAM_NAMES[program_slot()]);
        ni = patch_create(&p);
        if (ni >= 0) {
            patch_set_current(ni);
            preset_name_set(patch_name_of(ni));
            preset_category = patch_category_of(ni);
            g_patchDirty = 0;
            action_set("SAVED COPY");
            list_ensure_visible(ni);
        } else {
            action_set("SAVE FAILED");
        }
        store_state();
        status_pending = 1;
        patch_list_pending = 1;
        return ni >= 0;
    }
}

/* Editor Save As: a new user patch from the working state, under the
 * given name (empty = "<current> Copy" style unique name) and category
 * (negative = keep the loaded patch's category, which capture took). */
static int patch_save_as_name(const char *name, int category)
{
    PDPatch p;
    int ni;
    patch_capture(&p, NULL);
    if (category >= 0 && category < PD_CAT_COUNT) p.category = category;
    if (name && name[0]) {
        patch_sanitize_name(p.name, PD_PATCH_NAME_MAX, name, preset_name);
    } else {
        char nm[PD_PATCH_NAME_MAX];
        patch_unique_copy_name(preset_name, nm, (int)sizeof nm);
        patch_sanitize_name(p.name, PD_PATCH_NAME_MAX, nm, preset_name);
    }
    ni = patch_create(&p);
    if (ni >= 0) {
        patch_set_current(ni);
        preset_name_set(patch_name_of(ni));
        preset_category = patch_category_of(ni);
        g_patchDirty = 0;
        action_set("SAVED COPY");
        list_ensure_visible(ni);
    } else {
        action_set("SAVE FAILED");
    }
    store_state();
    status_pending = 1;
    patch_list_pending = 1;
    pad_list_pending = 1;
    return ni;
}

static int patch_duplicate_index(int index)
{
    PDPatch work;
    const PDPatch *src = 0;
    int ni;
    if (index < 0 || index >= patch_count()) return -1;
    if (index == patch_current_index()) {
        patch_capture(&work, NULL);         /* duplicate the working state */
        src = &work;
    }
    ni = patch_duplicate(index, src);
    action_set(ni >= 0 ? "DUPLICATED" : "DUP FAILED");
    status_pending = 1;
    patch_list_pending = 1;
    return ni;
}

static int patch_delete_index(int index)
{
    int prog, wasCurrent;
    if (!patch_is_user(index)) {
        action_set("FACTORY KEPT");
        return -1;
    }
    prog = patch_program_of(index);
    wasCurrent = index == patch_current_index();
    if (patch_delete_patch(index) != 0) {
        action_set("DELETE FAILED");
        return -1;
    }
    action_set("DELETED");
    status_pending = 1;
    patch_list_pending = 1;
    if (wasCurrent) patch_load_index(prog);   /* fall back to its factory base */
    return 0;
}

static int patch_rename_index(int index, const char *name)
{
    if (patch_rename(index, name) != 0) {
        action_set("RENAME FAILED");
        return -1;
    }
    if (index == patch_current_index())
        preset_name_set(patch_name_of(index));
    action_set("RENAMED");
    status_pending = 1;
    patch_list_pending = 1;
    return 0;
}

static int patch_set_category_index(int index, int category)
{
    if (patch_set_category(index, category) != 0) {
        action_set("CATEGORY FAILED");
        return -1;
    }
    if (index == patch_current_index())
        preset_category = category;
    action_set("CATEGORIZED");
    status_pending = 1;
    patch_list_pending = 1;
    return 0;
}

/* Put a General MIDI drum instrument (notes 35..81, the GM_DRUMS table)
 * on one pad of the working copy. Only the working state changes -
 * factory defaults are untouched - and it sticks when the copy is
 * saved. The pad also answers the GM notes its base kit links it to,
 * like any designed pad. */
static int patch_assign_gm_pad(int pad, int gm_note)
{
    int prog;
    const PDInstr *gm;
    PDDesignSlot before;
    if (pad < 0 || pad > 15 || gm_note < 35 || gm_note > 81) return -1;
    prog = program_slot();
    if (!pd_is_pad_preset(prog)) {
        action_set("PAD PROGRAM ONLY");
        return -1;
    }
    gm = &GM_DRUMS[gm_note - 35];
    if (gm->kind == K_NONE) return -1;
    physical_drummer_design_get(prog, pad, &before);
    if (before.kind == gm->kind && before.freq == gm->freq && before.p1 == gm->p1 &&
        before.p2 == gm->p2 && before.pan == gm->pan && before.gain == gm->gain)
        return 0;   /* already that instrument */
    physical_drummer_design_set(prog, pad, gm->kind, gm->freq, gm->p1, gm->p2, gm->pan, gm->gain);
    patch_mark_dirty();
    action_set("GM PAD SET");
    status_pending = 1;
    patch_list_pending = 1;
    pad_list_pending = 1;
    return 0;
}

/* Set (or clear, with an empty name) a pad's custom title on the working
   copy. The title is stored in the patch and posted back to the Editor,
   where the pad grid/dialogs prefer it over the derived instrument name. */
static int patch_set_pad_name(int pad, const char *name)
{
    char clean[PD_PAD_NAME_MAX];
    int i = 0, last = 0;
    pd_zero(clean, (int)sizeof clean);
    if (pad < 0 || pad > 15) return -1;
    while (name && name[i] && i < PD_PAD_NAME_MAX - 1)
    {
        unsigned char c = (unsigned char)name[i];
        if (c < ' ' || c == ':' || c == ';' || c == '|') c = (c == '\t') ? ' ' : '-';
        clean[i] = (char)c;
        if (c != ' ') last = i + 1;
        i++;
    }
    clean[last] = 0;
    {
        int prog = program_slot(), same = 1, j;
        for (j = 0; j < PD_PAD_NAME_MAX; j++)
            if (g_padNames[prog][pad][j] != clean[j]) { same = 0; break; }
        if (same) return 0;
        for (j = 0; j < PD_PAD_NAME_MAX; j++) g_padNames[prog][pad][j] = clean[j];
    }
    patch_mark_dirty();
    action_set("PAD RENAMED");
    status_pending = 1;
    pad_list_pending = 1;
    return 0;
}

/* ---- import / export -----------------------------------------------------
 * A patch file is exactly the PDPatch bytes of the store file. Export
 * writes them to a media file ("VIBE FM/physical-drummer/<name>.pd" on
 * the host's writable source) and posts them to the Editor for a direct
 * download. Import comes from a dropped media file or an Editor upload,
 * lands in the library via patch_import_bytes, and loads straight away. */
static int patch_import_and_load(const uint8_t *data, int len)
{
    int ni = patch_import_bytes(data, len);
    if (ni < 0) {
        action_set("IMPORT FAILED");
        return -1;
    }
    patch_load_index(ni);
    action_set("IMPORTED");
    status_pending = 1;
    patch_list_pending = 1;
    return ni;
}

static void media_make_filename(const char *name, char *dst, int max)
{
    int i = 0, j = 0;
    while (name && (name[i] == ' ' || name[i] == '.')) i++;   /* SDK: a part must not start with '.' */
    while (name && name[i] && j < max - 5)
    {
        unsigned char c = (unsigned char)name[i++];
        if (c < 32 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') c = '_';
        dst[j++] = (char)c;
    }
    /* never cut a UTF-8 sequence in half (the SDK validates the name) */
    if (name && name[i]) {
        while (j > 0 && ((unsigned char)dst[j - 1] & 0xC0) == 0x80) j--;
        if (j > 0 && (((unsigned char)dst[j - 1] & 0xE0) == 0xC0 ||
                      ((unsigned char)dst[j - 1] & 0xF0) == 0xE0 ||
                      ((unsigned char)dst[j - 1] & 0xF8) == 0xF0)) j--;
    }
    while (j > 0 && (dst[j - 1] == ' ' || dst[j - 1] == '.')) j--;
    if (j == 0) {
        const char *dflt = "Patch";
        while (*dflt) dst[j++] = *dflt++;
    }
    if (!(j >= 3 && dst[j - 3] == '.' &&
          (dst[j - 2] == 'p' || dst[j - 2] == 'P') && (dst[j - 1] == 'd' || dst[j - 1] == 'D')))
    {
        dst[j++] = '.'; dst[j++] = 'p'; dst[j++] = 'd';
    }
    dst[j] = 0;
}

static int patch_export_start(const PDPatch *src, int wantMedia)
{
    int i = 0;
    post_patch = *src;
    patch_seal(&post_patch);
    while (post_patch.name[i] && i < (int)sizeof export_name - 1) {
        export_name[i] = post_patch.name[i];
        i++;
    }
    export_name[i] = 0;
    file_post_pending = 1;   /* the Editor download gets the bytes either way */
    if (!wantMedia) return 0;
    if (media_state != MEDIA_IDLE) { action_set("MEDIA BUSY"); return -1; }
    media_patch = post_patch;
    media_make_filename(media_patch.name, media_name, (int)sizeof media_name);
    media_wpath[0] = 0;
    media_handle = 0;
    media_exp_got = 0;
    media_wait = 0;
    media_add_tried = 0;
    media_add_result = 0;
    media_export_wanted = 1;
    media_close_pending = 0;
    media_state = MEDIA_EXPORT_CREATE;
    action_set("EXPORTING");
    return 0;
}

static int patch_export_index(int index, int wantMedia)
{
    PDPatch p;
    if (index < 0 || index >= patch_count()) return -1;
    if (ui_page == UI_PADS) pad_edit_commit();
    if (index == patch_current_index() && g_patchDirty) patch_capture(&p, NULL);
    else if (patch_read(index, &p) != 0) return -1;
    return patch_export_start(&p, wantMedia);
}

/* Take one dropped file (if any) into the import slot/queue.
   Returns 1 if a path was taken. */
static int media_poll_dropped(void)
{
    char path[VIBE_MEDIA_PATH];
    int pad, x, y, i;
    if (vibe_media_dropped(path, (int)sizeof path, &pad, &x, &y) != 1) return 0;
    if (media_state == MEDIA_IDLE && !media_pending_flag) {
        for (i = 0; path[i] && i < (int)sizeof media_path - 1; i++) media_path[i] = path[i];
        media_path[i] = 0;
        media_got = 0;
        media_total = 0;
        media_state = MEDIA_IMPORT_STAT;
        action_set("IMPORTING");
    } else if (!media_pending_flag) {
        for (i = 0; path[i] && i < (int)sizeof media_pending_path - 1; i++) media_pending_path[i] = path[i];
        media_pending_path[i] = 0;
        media_pending_flag = 1;
    }
    return 1;
}

/* Is there a writable media source? (sources lines: "<key>\t<flags>\t<label>",
   flags may contain 'w'). Returns 1 if yes or unknown (old host: -1). */
static int media_has_writable(void)
{
    static char buf[512];
    int n = vibe_media_sources(buf, (int)sizeof buf - 1);
    int i = 0;
    if (n <= 0) return 1;
    if (n >= (int)sizeof buf - 1) n = (int)sizeof buf - 2;
    buf[n] = 0;
    while (i < n) {
        int j = i;
        while (j < n && buf[j] != '\t') j++;
        if (j < n) {   /* flags field */
            int k;
            for (k = j + 1; k < n && buf[k] != '\t' && buf[k] != '\n'; k++)
                if (buf[k] == 'w') return 1;
        }
        while (j < n && buf[j] != '\n') j++;
        i = j + 1;
    }
    return 0;
}

static void media_fail(const char *msg)
{
    if (media_state >= MEDIA_EXPORT_CREATE && media_state <= MEDIA_EXPORT_CLOSE) {
        media_done_ok = 0;
        media_done_pending = 1;
    }
    media_export_wanted = 0;
    media_state = MEDIA_IDLE;
    media_got = 0;
    media_total = 0;
    media_exp_got = 0;
    media_wait = 0;
    action_set(msg);
}

static void media_export_done(void)
{
    media_state = MEDIA_IDLE;
    media_export_wanted = 0;
    media_exp_got = 0;
    media_wait = 0;
    media_done_ok = 1;
    media_done_pending = 1;
    action_set("EXPORTED");
    status_pending = 1;
}

/* One media attempt per ~6 draws (~10/s at 60 fps): hosts answer
   VIBE_MEDIA_PENDING while their reader/writer thread catches up, and
   hammering create/stat every draw only spams them. A step that stays
   pending for ~120 attempts (~12 s, e.g. while a folder pick is open)
   gives up instead of hanging. */
static void media_step(void)
{
    if (media_state == MEDIA_IDLE && media_pending_flag) {
        int i;
        for (i = 0; media_pending_path[i] && i < (int)sizeof media_path - 1; i++)
            media_path[i] = media_pending_path[i];
        media_path[i] = 0;
        media_pending_flag = 0;
        media_got = 0;
        media_total = 0;
        media_wait = 0;
        media_state = MEDIA_IMPORT_STAT;
        action_set("IMPORTING");
    }
    if (media_state == MEDIA_IDLE) return;
    if (++media_tick % 6) return;
    switch (media_state) {
    case MEDIA_EXPORT_CREATE: {
        int h = vibe_media_create(media_name, media_wpath, (int)sizeof media_wpath);
        if (h > 0) {
            media_handle = h;
            media_exp_got = 0;
            media_wait = 0;
            media_state = MEDIA_EXPORT_APPEND;
        } else if (h == VIBE_MEDIA_PENDING) {
            if (++media_wait > 120) media_fail("EXPORT FAILED");
        } else if (!media_add_tried) {
            /* no writable source (yet): ask the host to let the user pick
               a folder, then keep retrying create */
            media_add_tried = 1;
            media_add_result = vibe_media_add(1);
            media_wait = 0;
            action_set("PICK MEDIA FOLDER");
        } else if (media_add_tried == 1 && media_add_result > 0) {
            /* picker asked and answered 1: the user may take as long as
               they need - park the export (stay wanted) instead of
               timing out mid-pick; the SOURCES event resumes it */
            if (++media_wait > 120) {
                media_state = MEDIA_IDLE;
                media_wait = 0;
                action_set("PICK MEDIA FOLDER");
            }
        } else if (++media_wait > 120) media_fail("EXPORT FAILED");
        break;
    }
    case MEDIA_EXPORT_APPEND: {
        int want = (int)sizeof media_patch - media_exp_got;
        int r;
        if (want > 512) want = 512;
        r = vibe_media_append(media_handle, ((const uint8_t *)&media_patch) + media_exp_got, want);
        if (r == 0) {
            media_exp_got += want;
            media_wait = 0;
            if (media_exp_got >= (int)sizeof media_patch) media_state = MEDIA_EXPORT_CLOSE;
        } else if (r == VIBE_MEDIA_PENDING) {
            if (++media_wait > 120) { vibe_media_close(media_handle, 0); media_fail("EXPORT FAILED"); }
        } else {
            vibe_media_close(media_handle, 0);
            media_fail("EXPORT FAILED");
        }
        break;
    }
    case MEDIA_EXPORT_CLOSE: {
        int r = vibe_media_close(media_handle, 1);
        if (r == 0 || (r < 0 && media_close_pending)) {
            /* 2nd form: a previous close answered PENDING and the host
               has since finished it (handle gone) - that is success */
            media_export_done();
        } else if (r == VIBE_MEDIA_PENDING) {
            media_close_pending = 1;
            if (++media_wait > 120) media_fail("EXPORT FAILED");
        } else media_fail("EXPORT FAILED");
        break;
    }
    case MEDIA_IMPORT_STAT: {
        uint64_t bytes = 0;
        int64_t mtime = 0;
        int r = vibe_media_stat(media_path, &bytes, &mtime);
        if (r == 1) {
            if (bytes == 0 || bytes > sizeof(PDPatch)) media_fail("IMPORT FAILED");
            else { media_total = (int)bytes; media_got = 0; media_wait = 0; media_state = MEDIA_IMPORT_READ; }
        } else if (r == VIBE_MEDIA_PENDING) {
            if (++media_wait > 120) media_fail("IMPORT FAILED");
        } else media_fail("IMPORT FAILED");
        break;
    }
    case MEDIA_IMPORT_READ: {
        int want = media_total - media_got;
        int r;
        if (want > 512) want = 512;
        r = vibe_media_read(media_path, (uint64_t)media_got, media_buf + media_got, want);
        if (r > 0) {
            media_got += r;
            media_wait = 0;
            if (media_got >= media_total) {
                media_state = MEDIA_IDLE;
                patch_import_and_load(media_buf, media_total);
                media_got = 0;
                media_total = 0;
            }
        } else if (r == VIBE_MEDIA_PENDING) {
            if (++media_wait > 120) media_fail("IMPORT FAILED");
        } else {
            media_fail("IMPORT FAILED");   /* -1 gone, or 0 before the expected size */
        }
        break;
    }
    default: break;
    }
}

/* ---- demo --------------------------------------------------------------- */
/* A two-bar groove at 120 BPM.  For the pitched programs the same pattern is
   mapped onto the program's root note, so the demo also shows those sounds. */
typedef struct { uint16_t t_ms; int8_t note; uint8_t vel; } demo_step;

static const demo_step DEMO[] = {
    {    0, 36, 118 }, {    0, 42,  86 }, {    0, 49, 100 },
    {  250, 42,  74 },
    {  500, 38, 108 }, {  500, 42,  82 },
    {  750, 42,  74 },
    { 1000, 36, 112 }, { 1000, 42,  86 },
    { 1250, 36,  70 }, { 1250, 42,  70 },
    { 1500, 38, 106 }, { 1500, 42,  82 },
    { 1750, 42,  74 }, { 1750, 51,  64 },
    { 2000, 36, 112 }, { 2000, 42,  86 },
    { 2250, 42,  74 },
    { 2500, 38, 106 }, { 2500, 42,  82 },
    { 2750, 42,  74 }, { 2750, 46,  92 },
    { 3000, 36, 112 }, { 3000, 42,  86 },
    { 3250, 38,  98 }, { 3250, 42,  70 },
    { 3500, 36,  82 }, { 3500, 38, 102 }, { 3500, 42,  82 },
    { 3750, 45,  92 }, { 3750, 42,  74 }
};
#define DEMO_COUNT ((int)(sizeof DEMO / sizeof DEMO[0]))
#define DEMO_END_MS 4000

typedef struct { int note; float at; } demo_release;
static demo_release DEMO_REL[64];
static int demo_rel_n, demo_index;
static float demo_phase, AUDIO_TIME = 0.0f;
static float AUDIO_SR = 48000.0f;

static void demo_reset(void)
{
    demo_index = 0;
    demo_rel_n = 0;
    demo_phase = 0.0f;
}

static void toggle_demo(void)
{
    int playing = aget(&demo_playing);
    aset(&demo_cmd, playing ? 2 : 1);
    action_set(playing ? "DEMO OFF" : "DEMO ON");
}

static void stop_demo(void)
{
    aset(&demo_cmd, 2);
}

static int demo_note(int note)
{
    int prog = program_slot();
    int root;
    if (pd_is_pad_preset(prog)) return note;
    root = pd_root_note(prog);
    switch (note) {
    case 36: return root;
    case 38: return root + 7;
    case 42: return root + 12;
    case 45: return root + 4;
    case 46: return root + 9;
    case 49: return root + 16;
    case 51: return root + 14;
    default: return root + note % 12;
    }
}

static void demo_activity(int note, int vel);   /* defined with midi_activity below */

static void run_demo(int frames)
{
    int cmd = __atomic_exchange_n(&demo_cmd, 0, __ATOMIC_ACQ_REL);
    int playing;
    int i;

    if (cmd) {
        physical_drummer_all_off();
        demo_reset();
        playing = cmd == 1 ? 1 : 0;
        aset(&demo_playing, playing);
    }
    playing = aget(&demo_playing);
    if (!playing) return;

    i = 0;
    while (i < demo_rel_n) {
        if (DEMO_REL[i].at <= demo_phase) {
            physical_drummer_note_off(DEMO_REL[i].note);
            DEMO_REL[i] = DEMO_REL[--demo_rel_n];
        } else i++;
    }

    while (demo_index < DEMO_COUNT && (float)DEMO[demo_index].t_ms * 0.001f <= demo_phase) {
        const demo_step *s = &DEMO[demo_index++];
        int n = demo_note(s->note);
        if (n < 0) n = 0;
        if (n > 127) n = 127;
        physical_drummer_note_on(n, s->vel);
        demo_activity(n, s->vel);   /* light the device + Editor pad, like MIDI */
        if (demo_rel_n < (int)(sizeof DEMO_REL / sizeof DEMO_REL[0])) {
            DEMO_REL[demo_rel_n].note = n;
            DEMO_REL[demo_rel_n].at = demo_phase + 0.35f;
            demo_rel_n++;
        }
    }
    demo_phase += (float)frames / AUDIO_SR;
    if (demo_index >= DEMO_COUNT && demo_phase >= (float)DEMO_END_MS * 0.001f) {
        physical_drummer_all_off();
        demo_reset();
    }
}

/* A preset row tapped with the finger auditions one short note. */
static volatile int audition_req;
static int audition_note = -1;
static float audition_until;

static void post_audition(int note)
{
    if (note < 0) note = 0;
    if (note > 126) note = 126;
    aset(&audition_req, note + 1);
}

static void post_preset_audition(int slot)
{
    post_audition(pd_is_pad_preset(slot) ? PD_PAD_NOTE_BASE + 1 : pd_root_note(slot));
}

static void run_audition(void)
{
    int req = aget(&audition_req);
    if (req) {
        aset(&audition_req, 0);
        if (audition_note >= 0) physical_drummer_note_off(audition_note);
        audition_note = req - 1;
        physical_drummer_note_on(audition_note, 104);
        demo_activity(audition_note, 104);
        audition_until = AUDIO_TIME + 0.55f;
    }
    if (audition_note >= 0 && AUDIO_TIME >= audition_until) {
        physical_drummer_note_off(audition_note);
        audition_note = -1;
    }
}

/* ---- audio control snapshots -------------------------------------------- */
static physical_drummer_ctrl JC;

static void fill_controls(void)
{
    JC.brightness = q1000(aget(&g_params[P_BRIGHTNESS]));
    JC.decay      = q1000(aget(&g_params[P_DECAY]));
    JC.hardness   = q1000(aget(&g_params[P_HARDNESS]));
    JC.metallic   = q1000(aget(&g_params[P_METALLIC]));
    JC.body       = q1000(aget(&g_params[P_BODY]));
    JC.body_q     = q1000(aget(&g_params[P_BODY_Q]));
    JC.humanize   = q1000(aget(&g_params[P_HUMANIZE]));
    JC.reverb     = q1000(aget(&g_params[P_REVERB]));
    JC.space      = q1000(aget(&g_params[P_SPACE]));
    JC.width      = q1000(aget(&g_params[P_WIDTH]));
    JC.tune       = q1000(aget(&g_params[P_TUNE]));
    JC.transpose  = (float)((int)(q1000(aget(&g_params[P_OCTAVE])) + (q1000(aget(&g_params[P_OCTAVE])) >= 0.0f ? 0.5f : -0.5f)) * 12
                          + (int)(q1000(aget(&g_params[P_TRANSPOSE])) + (q1000(aget(&g_params[P_TRANSPOSE])) >= 0.0f ? 0.5f : -0.5f)));

    /* Publish before the note queue is drained: note_on() uses the engine's
       current controls, not the values held in the control flow. */
    physical_drummer_set_ctrl(&JC);
    physical_drummer_set_program(program_slot());
}

/* ---- events ------------------------------------------------------------- */
static int g_pad_note[16];

/* Which pad a sounding note belongs to (for MIDI-activity lighting):
   the pad-layout notes 84-99, a designed pad answering this GM note,
   the kit pad standing for this GM note (GM_LINK), or - on keyboard
   programs - the pad at this offset from the root note. -1 = none. */
static int midi_flash_pad(int note)
{
    int prog = program_slot();
    if (!pd_is_pad_preset(prog)) {
        int rel = note - pd_root_note(prog);
        return (rel >= 0 && rel < 16) ? rel : -1;
    }
    if (note >= PD_PAD_NOTE_BASE && note < PD_PAD_NOTE_BASE + 16)
        return note - PD_PAD_NOTE_BASE;
    {
        int p = -1;
        (void)instrument_for(prog, note, &p);
        if (p >= 0) return p;
    }
    if (note >= 35 && note <= 81) {
        const uint8_t (*lk)[2] = GM_LINK[gm_link_table(prog)];
        int i;
        for (i = 0; i < 16; i++)
            if (lk[i][0] == note || lk[i][1] == note) return i;
    }
    return -1;
}

static void midi_activity(int note, int vel)
{
    int pad;
    if (vel <= 0 || note < 0 || note > 127) return;
    pad = midi_flash_pad(note);
    if (pad >= 0) aset(&g_pad_flash[pad], 10);
    if (g_midi_qw - g_midi_qr >= MFQ) return;
    g_midi_q[g_midi_qw & (MFQ - 1)].pad = (int8_t)pad;
    g_midi_q[g_midi_qw & (MFQ - 1)].note = (int16_t)note;
    g_midi_q[g_midi_qw & (MFQ - 1)].vel = (uint8_t)(vel > 127 ? 127 : vel);
    g_midi_qw++;
}

/* Same activity for hits sounded in the audio flow (demo groove,
   preset audition): flash the device LED atomically and queue for the
   draw flow to post to the Editor (vibe_editor_post is not audio-safe). */
static void demo_activity(int note, int vel)
{
    int pad;
    uint32_t w, r;
    if (vel <= 0 || note < 0 || note > 127) return;
    pad = midi_flash_pad(note);
    if (pad >= 0) aset(&g_pad_flash[pad], 10);
    w = __atomic_load_n(&g_demo_qw, __ATOMIC_ACQUIRE);
    r = __atomic_load_n(&g_demo_qr, __ATOMIC_ACQUIRE);
    if (w - r >= MFQ) return;
    g_demo_q[w & (MFQ - 1)].pad = (int8_t)pad;
    g_demo_q[w & (MFQ - 1)].note = (int16_t)note;
    g_demo_q[w & (MFQ - 1)].vel = (uint8_t)(vel > 127 ? 127 : vel);
    __atomic_store_n(&g_demo_qw, w + 1, __ATOMIC_RELEASE);
}

static void pad_down(int pad, int velocity)
{
    int prog = program_slot();
    int v;
    int note;

    if (pad < 0 || pad > 15) return;
    /* Pads always play the loaded patch's pads, on every page (the
       preset browser is navigated with DATA/ENC/F-keys/touch rows).
       On the PADS page a pad press also selects that pad for editing
       (committing the previous pad's edits first, via the dz_pad hook). */
    if (ui_page == UI_PADS) set_param(P_DZ_PAD, (float)pad);
    v = velocity;
    if (v < 1) v = 100;
    if (v > 127) v = 127;
    note = pd_is_pad_preset(prog) ? pd_pad_note(prog, pad) : pd_root_note(prog) + pad;
    g_pad_note[pad] = note;
    q_push(note, v);
    midi_activity(note, v);   /* light the Editor pad too */
    aset(&g_pad_hit[pad], 1);
}

static void pad_up(int pad)
{
    if (pad < 0 || pad > 15) return;
    q_push(g_pad_note[pad], 0);
    aset(&g_pad_hit[pad], 0);
}

static void handle_button(int id)
{
    if (id >= VB_K1 && id <= VB_K6) {
        ui_page = id - VB_K1;
        help = 0;
        action_set(PAGE_NAMES[ui_page]);
        return;
    }
    switch (id) {
    case VB_F1:
        ui_page = (ui_page + 1) % UI_N;
        help = 0;
        action_set(PAGE_NAMES[ui_page]);
        break;
    case VB_F2:
        help = 0;
        prev_next(-1);
        break;
    case VB_F3: case VB_PLAY: toggle_demo(); break;
    case VB_F4:
        help = 0;
        prev_next(1);
        break;
    case VB_F5: case VB_HOME: case VB_MENU:
        help = !help;
        action_set(help ? "HELP" : "READY");
        break;
    case VB_F6:
        help = 0;
        if (shift_down) patch_export_index(patch_current_index(), 1);
        else patch_save_current(0);
        break;
    case VB_RETURN:
        help = 0;
        if (ui_page == UI_PRESETS && preset_browse) {
            preset_browse = 0;   /* back up to the category choice */
            action_set("CATEGORIES");
            break;
        }
        ui_page = UI_PRESETS;
        action_set("PRESETS");
        break;
    case VB_LEFT:
        help = 0;
        prev_next(-1);
        break;
    case VB_RIGHT:
        help = 0;
        prev_next(1);
        break;
    case VB_REC: stop_demo(); q_push(0, -1); action_set("PANIC"); break;
    case VB_STOP: stop_demo(); q_push(0, -1); action_set("STOP"); break;
    case VB_OCT_DOWN: nudge(P_OCTAVE, -1.0f); break;
    case VB_OCT_UP: nudge(P_OCTAVE, 1.0f); break;
    case VB_ENTER: case VB_DATA_PUSH:
        if (ui_page == UI_PRESETS && !preset_browse) {
            preset_browse = 1;   /* category chosen: now pick a patch in it */
            list_top = 0;
            action_set(patch_category_name(preset_category));
        } else if (ui_page == UI_PRESETS) { ui_page = UI_VOICE; action_set("VOICE"); }
        break;
    default: break;
    }
}

/* Editor -> firmware bytes. Names ride as the remaining bytes (the
   manager sanitises them). Patch operations answer by re-posting the
   status line and the patch list from vibe_on_draw:
     0x60 list          0x61 load [index]      0x62 save
     0x63 save as [category] [name]   (>2 = keep current category)
     0x64 rename [index] [name]
     0x65 duplicate [index]                     0x66 delete [index]
     0x67 set category [index] [category]
     0x70 pad = GM drum [pad] [gm note 35..81]
     0x71 export [index]   0x72 import next dropped file
     0x73 upload begin [total lo] [total hi]   0x74 upload chunk [bytes...]
     0x75 set pad name [pad] [name bytes...]   (empty name clears)
     0x76 post patch bytes only [index]   (no media write; Editor download) */
static void editor_name(const uint8_t *bytes, int n, int from, char *dst, int max)
{
    int i = 0;
    while (from + i < n && i < max - 1) { dst[i] = (char)bytes[from + i]; i++; }
    dst[i] = 0;
}

static void handle_editor(const uint8_t *bytes, int n)
{
    if (!bytes || n < 1) return;
    switch (bytes[0]) {
    case 0x20: status_pending = 1; break;
    case 0x21: patch_save_current(0); break;
    case 0x22: stop_demo(); q_push(0, -1); action_set("PANIC"); break;
    case 0x23: toggle_demo(); break;
    case 0x24: q_push(0, -1); break;
    case 0x40:
        if (n >= 2 && bytes[1] < PD_PRESET_COUNT) patch_load_index(bytes[1]);
        break;
    case 0x50:
        if (n >= 3) q_push(bytes[1], bytes[2]);
        break;
    case 0x60: patch_list_pending = 1; pad_list_pending = 1; status_pending = 1; break;
    case 0x61:
        if (n >= 2) patch_load_index(bytes[1]);
        break;
    case 0x62: patch_save_current(0); break;
    case 0x63: {
        char nm[PD_PATCH_NAME_MAX];
        int cat = (n >= 2 && bytes[1] < PD_CAT_COUNT) ? bytes[1] : -1;
        editor_name(bytes, n, 2, nm, (int)sizeof nm);
        patch_save_as_name(nm, cat);
        break;
    }
    case 0x64:
        if (n >= 3) {
            char nm[PD_PATCH_NAME_MAX];
            editor_name(bytes, n, 2, nm, (int)sizeof nm);
            patch_rename_index(bytes[1], nm);
        }
        break;
    case 0x65:
        if (n >= 2) patch_duplicate_index(bytes[1]);
        break;
    case 0x66:
        if (n >= 2) patch_delete_index(bytes[1]);
        break;
    case 0x67:
        if (n >= 3) patch_set_category_index(bytes[1], bytes[2]);
        break;
    case 0x70:
        if (n >= 3) patch_assign_gm_pad(bytes[1], bytes[2]);
        break;
    case 0x71:
        if (n >= 2) patch_export_index(bytes[1], 1);
        break;
    case 0x72:
        if (!media_poll_dropped() && media_state == MEDIA_IDLE && !media_pending_flag)
            action_set("DROP .PD FILE");
        break;
    case 0x73:
        if (n >= 3) {
            int total = bytes[1] | ((int)bytes[2] << 8);
            if (total >= 16 && total <= (int)sizeof(PDPatch)) {
                ed_import_total = total;
                ed_import_got = 0;
                action_set("IMPORTING");
            } else {
                ed_import_total = 0;
                ed_import_got = 0;
                action_set("IMPORT FAILED");
            }
        }
        break;
    case 0x74:
        if (ed_import_total > 0 && n >= 1) {
            int i, ok = 1;
            for (i = 1; i < n; i++) {
                if (ed_import_got < ed_import_total) ed_import_buf[ed_import_got++] = bytes[i];
                else { ok = 0; break; }
            }
            if (!ok) {
                ed_import_total = 0;
                ed_import_got = 0;
                action_set("IMPORT FAILED");
            } else if (ed_import_got >= ed_import_total) {
                patch_import_and_load(ed_import_buf, ed_import_total);
                ed_import_total = 0;
                ed_import_got = 0;
            }
        }
        break;
    case 0x75:
        if (n >= 2) {
            char nm[PD_PAD_NAME_MAX];
            editor_name(bytes, n, 2, nm, (int)sizeof nm);
            patch_set_pad_name(bytes[1], nm);
        }
        break;
    case 0x76:
        if (n >= 2) patch_export_index(bytes[1], 0);
        break;
    default: break;
    }
}

void vibe_on_init(float sample_rate)
{
    int i;

    AUDIO_SR = sample_rate > 1000.0f ? sample_rate : 48000.0f;
    physical_drummer_init(AUDIO_SR);

    for (i = 0; i < P_COUNT; i++) {
        ui_vals[i] = PARAMS[i].def;
        aset(&g_params[i], scaled(PARAMS[i].def));
    }
    for (i = 0; i < 16; i++) aset(&g_pad_hit[i], 0);

    vibe_params(PARAMS, P_COUNT);
    vibe_param_groups(GROUPS);
    vibe_editor_cards(CARDS, CARD_COUNT);
    vibe_editor_accent(0xE8B54A);
    vibe_editor_tab_color("PRESET", 0xE8B54A);
    vibe_editor_tab_color("VOICE", 0xBFE6F2);
    vibe_editor_tab_color("BODY", 0x7FE0B0);
    vibe_editor_tab_color("SPACE", 0xB79CF0);
    vibe_editor_tab_color("KEYS", 0xE8A13A);
    vibe_editor_tab_color("OUTPUT", 0xC9C0D4);
    vibe_editor_tab_color("DESIGNER", 0xE06A6A);
    for (i = 0; i < P_COUNT; i++) {
        if (PARAMS[i].steps > 1) vibe_editor_control(i, VIBE_CTL_MENU);
        else if (PARAMS[i].max <= 1.0f) vibe_editor_control(i, VIBE_CTL_KNOB);
        else vibe_editor_control(i, VIBE_CTL_SLIDER);
    }
    vibe_editor_control(P_TUNE, VIBE_CTL_BIPOLAR);
    vibe_editor_control(P_TRANSPOSE, VIBE_CTL_BIPOLAR);
    vibe_editor_control(P_DZ_PAN, VIBE_CTL_BIPOLAR);
    vibe_editor_button("PRESET", "DEMO", 900);
    vibe_editor_button("PRESET", "PANIC", 901);
    vibe_editor_button("PRESET", "SAVE", 902);
    vibe_editor_button("PRESET", "PREV", 903);
    vibe_editor_button("PRESET", "NEXT", 904);
    vibe_editor_button("PRESET", "DUPLICATE", 905);
    vibe_editor_button("PRESET", "DELETE", 906);
    vibe_editor_button("PRESET", "EXPORT .PD", 907);

    vibe_param_help(P_PROGRAM, "Seventeen kits and instruments. On PRESETS, turn DATA to choose; a pad auditions it.");
    vibe_param_help(P_BRIGHTNESS, "Weight of the upper modes. Low is dark and wooden, high is bright and cutting.");
    vibe_param_help(P_DECAY, "T60 of the skins, bars and cymbals. One engine becomes a tight kit or a long room.");
    vibe_param_help(P_HARDNESS, "Strike contact. Soft is round and felted, hard is bright and aggressive.");
    vibe_param_help(P_METALLIC, "Metal content of the cymbals, bells and cowbells.");
    vibe_param_help(P_BODY, "Shell and body resonance under the instrument.");
    vibe_param_help(P_BODY_Q, "Q of the body resonance. Low is a soft shell, high is a narrow knock.");
    vibe_param_help(P_HUMANIZE, "Tiny random timing, level and tune changes so repeated hits are not identical.");
    vibe_param_help(P_TUNE, "Fine tune the whole instrument by up to one octave.");
    vibe_param_help(P_REVERB, "Send to the small room.");
    vibe_param_help(P_SPACE, "Room size: short and dry to long and airy.");
    vibe_param_help(P_WIDTH, "Stereo spread of the kit and the room.");
    vibe_param_help(P_OCTAVE, "Octave for the pitched keyboard programs.");
    vibe_param_help(P_TRANSPOSE, "Transpose for the pitched keyboard programs.");
    vibe_param_help(P_MASTER, "Output level after the room and the soft limiter.");

    patch_manager_init();
    patch_restore_last();
    media_poll_dropped();   /* also the SDK's ask: hosts then let files be dropped */

    vibe_notes(VIBE_NOTES | VIBE_NOTES_OWN_OCTAVE);
    vibe_keys_octave(1);
    vf_mode(VF_ALWAYS);
    vf_clicks(1);
    vf_enable(0);                 /* the start page uses DATA itself */
    vf_set_focus(P_BRIGHTNESS);

    g_qw = g_qr = 0;
    demo_index = 0;
    demo_rel_n = 0;
    demo_phase = 0.0f;
    AUDIO_TIME = 0.0f;
    audition_note = -1;
    audition_until = 0.0f;
    aset(&audition_req, 0);
    aset(&demo_cmd, 0);
    aset(&demo_playing, 0);
    aset(&meter_x1000, 0);
    aset(&voices_x1, 0);
    ui_page = UI_PRESETS;
    help = 0;
    action_set("READY");
    status_pending = 1;
}

void vibe_on_event(const vibe_event *e)
{
    int id = -1, r;
    if (!e) return;

    r = vf_event(e, &id);                 /* FOCUS always gets the first look */
    if (r == VF_CHANGED && id >= 0 && id < P_COUNT) { set_param(id, ui_vals[id]); return; }
    if (r == VF_PRESS) {
        if (id >= VB_F1 && id <= VB_K6) handle_button(id);
        else if (id == 900) toggle_demo();
        else if (id == 901) { stop_demo(); q_push(0, -1); action_set("PANIC"); }
        else if (id == 902) patch_save_current(0);
        else if (id == 903) prev_next(-1);
        else if (id == 904) prev_next(1);
        else if (id == 905) patch_duplicate_index(patch_current_index());
        else if (id == 906) patch_delete_index(patch_current_index());
        else if (id == 907) patch_export_index(patch_current_index(), 1);
        return;
    }
    if (r == VF_MOVED) return;

    if (e->type == VIBE_EV_NOTE) {
        int v = (int)(e->value * 127.0f + 0.5f);
        if (v < 1) v = 100;
        if (v > 127) v = 127;
        q_push((int)e->id, e->down ? v : 0);
        if (e->down) midi_activity((int)e->id, v);   /* device + Editor pad flash */
        return;
    }

    if (e->type == VIBE_EV_PAD) {
        int pad = (int)e->id & 15;
        if (e->down) {
            int v = (int)(e->value * 127.0f + 0.5f);
            pad_down(pad, v);
        } else
            pad_up(pad);
        return;
    }

    /* A host that still sends KEY events (without VIBE_NOTES): map them the
       way the device always has.  With VIBE_NOTES the keys arrive as notes. */
    if (e->type == VIBE_EV_KEY) {
        static int keyNote[64];
        int key = (int)e->id;
        if (key < 0 || key > 63) return;
        if (e->down) {
            int prog = program_slot();
            int v = (int)(e->value * 127.0f + 0.5f);
            if (v < 1) v = 100;
            if (v > 127) v = 127;
            keyNote[key] = (pd_is_keyboard_preset(prog) ? pd_root_note(prog) : 36) + key;
            q_push(keyNote[key], v);
            midi_activity(keyNote[key], v);
        } else
            q_push(keyNote[key], 0);
        return;
    }

    if (e->type == VIBE_EV_TOUCH) {
        int x, y;
        if (e->id != VIBE_TOUCH_DOWN || help) return;
        x = VIBE_TOUCH_X(e);
        y = VIBE_TOUCH_Y(e);
        if (y >= 40 && y < 68) {
            int t = (x * UI_N) / 480;
            if (t >= 0 && t < UI_N) {
                ui_page = t;
                help = 0;
                action_set(PAGE_NAMES[t]);
            }
            return;
        }
        if (ui_page == UI_PRESETS && y >= 76 && y < 247) {
            if (!preset_browse) {
                int row = (y - 82) / 54;
                if (row >= 0 && row < PD_CAT_COUNT && x >= 16 && x < 464) {
                    preset_category = row;
                    preset_browse = 1;
                    list_top = 0;
                    action_set(patch_category_name(preset_category));
                }
                return;
            }
            {
                int col = x >= 248 ? 1 : 0;
                int row = (y - 76) / 19;
                int idx = patch_index_in_category(preset_category, list_top + col * 9 + row);
                int inside = col ? (x < 464) : (x < 232);
                if (inside && row < 9 && idx >= 0) {
                    patch_load_index(idx);
                    post_preset_audition(patch_program_of(idx));
                }
            }
            return;
        }
        if (y >= 260 && y < 278) {
            if (x < 92) toggle_demo();
            else if (x < 182) { stop_demo(); q_push(0, -1); action_set("PANIC"); }
            else if (x < 272) patch_save_current(0);
            else if (x < 366) prev_next(-1);
            else prev_next(1);
            return;
        }
        return;
    }

    if (e->type == VIBE_EV_MIDI) {
        int st = e->midi[0] & 0xF0;
        if (st == 0xB0 && (e->midi[1] == 120 || e->midi[1] == 123)) q_push(0, -1);
        return;
    }
    if (e->type == VIBE_EV_PARAM) { set_param((int)e->id, e->value); return; }
    if (e->type == VIBE_EV_EDITOR_DATA) { handle_editor(vibe_editor_data(), (int)e->value); return; }
    if (e->type == VIBE_EV_EDITOR) {
        switch ((int)e->id) {
        case 900: toggle_demo(); break;
        case 901: stop_demo(); q_push(0, -1); action_set("PANIC"); break;
        case 902: patch_save_current(0); break;
        case 903: prev_next(-1); break;
        case 904: prev_next(1); break;
        case 905: patch_duplicate_index(patch_current_index()); break;
        case 906: patch_delete_index(patch_current_index()); break;
        case 907: patch_export_index(patch_current_index(), 1); break;
        default: break;
        }
        return;
    }
    if (e->type == VIBE_EV_SAVE) { patch_save_current(1); return; }
    if (e->type == VIBE_EV_MEDIA) {
        if (e->id == VIBE_MEDIA_EV_DROPPED) media_poll_dropped();
        else if (e->id == VIBE_MEDIA_EV_SOURCES) {
            media_wait = 0;   /* a folder arrived */
            if ((media_state == MEDIA_EXPORT_CREATE || media_export_wanted) && !media_has_writable()) {
                /* the picked folder is not writable: say so now instead
                   of retrying create forever (Editor download still works) */
                media_state = MEDIA_IDLE;
                media_export_wanted = 0;
                media_done_ok = 0;
                media_done_pending = 1;
                action_set("NO WRITABLE FOLDER");
            } else if (media_state == MEDIA_EXPORT_CREATE) {
                media_add_tried = 2;   /* pick consumed: later -1s fail by timeout */
            } else if (media_export_wanted) {
                media_add_tried = 2;
                media_state = MEDIA_EXPORT_CREATE;   /* resume the parked export */
                action_set("EXPORTING");
            }
        }
        else if (e->id == VIBE_MEDIA_EV_WRITTEN && media_state == MEDIA_EXPORT_CLOSE) media_export_done();
        return;
    }
    if (e->type == VIBE_EV_BUTTON) {
        if (e->id == VB_SHIFT) shift_down = e->down ? 1 : 0;
        if (e->down) handle_button((int)e->id);
        return;
    }
    if (e->type == VIBE_EV_ENCODER) {
        float d = e->value;
        if (d == 0.0f) return;
        if (e->id == VE_A) {
            ui_page = (ui_page + (d > 0 ? 1 : UI_N - 1)) % UI_N;
            help = 0;
            action_set(PAGE_NAMES[ui_page]);
            return;
        }
        if (e->id == VE_B) {
            if (ui_page == UI_PRESETS && !preset_browse) browse_category(d > 0 ? 1 : -1);
            else step_program(d > 0 ? 1 : -1);
            return;
        }
        if (e->id == VE_DATA && ui_page == UI_PRESETS) {
            if (!preset_browse) browse_category(d > 0 ? 1 : -1);
            else step_program(d > 0 ? 1 : -1);
            return;
        }
        if (e->id >= VE_1 && e->id <= VE_4) {
            if (ui_page == UI_PRESETS) return;
            nudge(page_param(ui_page, e->id - VE_1), d);
            return;
        }
    }
}

void vibe_on_audio(const float *in, float *outL, float *outR, int frames)
{
    int i, n = frames;
    float master, peak = 0.0f;
    uint32_t w;

    (void)in;
    if (!outL || !outR || n <= 0) return;
    if (n > VIBE_MAX_BLOCK) n = VIBE_MAX_BLOCK;

    AUDIO_TIME += (float)n / AUDIO_SR;
    fill_controls();

    w = g_qw;
    if (g_qr != w) {
        VIBE_ACQUIRE();
        while (g_qr != w) {
            NoteEv ev = g_q[g_qr & (QN - 1)];
            if (ev.vel > 0) physical_drummer_note_on(ev.note, ev.vel);
            else if (ev.vel == 0) physical_drummer_note_off(ev.note);
            else physical_drummer_all_off();
            g_qr++;
        }
    }

    run_audition();
    run_demo(n);
    physical_drummer_render(outL, outR, n);
    aset(&voices_x1, physical_drummer_voices());

    master = q1000(aget(&g_params[P_MASTER]));
    for (i = 0; i < n; i++) {
        float l = pd_tanh(outL[i] * master) * 0.98f;
        float r = pd_tanh(outR[i] * master) * 0.98f;
        float a = pd_absf(l), b = pd_absf(r);
        outL[i] = l;
        outR[i] = r;
        if (a > peak) peak = a;
        if (b > peak) peak = b;
    }
    for (i = n; i < frames; i++) { outL[i] = 0.0f; outR[i] = 0.0f; }
    aset(&meter_x1000, (int)(peak * 1000.0f));
}

/* ---- display ------------------------------------------------------------ */
#define C_BG     0x120C18u
#define C_PANEL  0x241A2Eu
#define C_PANEL2 0x33243Eu
#define C_GOLD   0xE8B54Au
#define C_ICE    0xBFE6F2u
#define C_CREAM  0xF6EFE2u
#define C_MUTED  0x9A8FA8u
#define C_GREEN  0x7FE0B0u
#define C_RED    0xE06A6Au

static const uint32_t TAB_COLOR[UI_N] = {
    C_GOLD, C_ICE, C_GREEN, 0xB79CF0u, 0xE8A13Au, 0xC9C0D4u, 0xFF9E64u
};

/* Each device pad flashes in its own colour (physical presses, incoming
   MIDI, demo and auditions alike); idle pads stay dim gold/ice. */
static const uint32_t PAD_FLASH_COLOR[16] = {
    0xFF3B30u, 0xFF9500u, 0xFFCC02u, 0x7ED321u,
    0x34C759u, 0x00C896u, 0x00C7BEu, 0x32ADE6u,
    0x0A84FFu, 0x5E5CE6u, 0xBF5AF2u, 0xE93D82u,
    0xFF375Fu, 0xFF6961u, 0xF5F5F7u, 0xFFD60Au
};

static void draw_bar(int x, int y, int w, int h, int id, uint32_t color)
{
    float lo = PARAMS[id].min, hi = PARAMS[id].max;
    float v = ui_vals[id];
    float t;
    int pos;
    if (PARAMS[id].steps > 1 || hi <= lo) return;
    t = (v - lo) / (hi - lo);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    pos = x + (int)(t * (float)w + 0.5f);
    if (lo < 0.0f && hi > 0.0f) {
        int mid = x + w / 2;
        vg_rect(mid - 1, y, 2, h, C_MUTED);
        if (pos > mid) vg_rect(mid + 1, y, pos - mid - 1, h, color);
        else if (pos < mid) vg_rect(pos, y, mid - pos - 1, h, color);
    } else if (pos > x) {
        vg_rect(x, y, pos - x, h, color);
    }
}

static void draw_value_card(int id, int x, int y, int w, int h, uint32_t color)
{
    char buf[24];
    vg_round(x, y, w, h, 5, C_PANEL);
    vg_text(PARAMS[id].name, x + 12, y + 4, VG_SMALL, C_MUTED, VG_LEFT);
    format_value(id, buf);
    vg_text(buf, x + w - 12, y + 1, VG_BIG, C_CREAM, VG_RIGHT);
    if (PARAMS[id].unit && PARAMS[id].unit[0])
        vg_text(PARAMS[id].unit, x + 12, y + 22, VG_SMALL, C_MUTED, VG_LEFT);
    draw_bar(x + 12, y + h - 7, w - 24, 3, id, color);
}

static void draw_small_button(int x, int y, int w, int h, const char *label)
{
    vg_round(x, y, w, h, 3, C_PANEL2);
    vg_text(label, x + 8, y + 2, VG_SMALL, C_CREAM, VG_LEFT);
}

/* Bounded string builders for the Editor posts (append_text caps at 180). */
static void app_text(char *dst, int max, int *n, const char *s)
{
    while (s && *s && *n < max - 1) dst[(*n)++] = *s++;
    dst[*n] = 0;
}

static void app_number(char *dst, int max, int *n, int v)
{
    char tmp[16];
    int i = 0, neg = v < 0;
    unsigned int x = neg ? (unsigned int)(-v) : (unsigned int)v;
    if (x == 0) tmp[i++] = '0';
    while (x) { tmp[i++] = (char)('0' + x % 10); x /= 10; }
    if (neg && *n < max - 1) dst[(*n)++] = '-';
    while (i > 0 && *n < max - 1) dst[(*n)++] = tmp[--i];
    dst[*n] = 0;
}

/* Fixed-point with 4 decimals, for the pad-design post (the Editor
   parses it with parseFloat; design depths need more than vg_ftoa's 2). */
static void app_float(char *dst, int max, int *n, float v)
{
    long long s, ip, fp;
    int div;
    double x;
    if (v != v) v = 0.0f;                       /* NaN */
    if (v > 1000000.0f) v = 1000000.0f;
    if (v < -1000000.0f) v = -1000000.0f;
    x = (double)v * 10000.0;
    s = (long long)(x >= 0.0 ? x + 0.5 : x - 0.5);
    if (s < 0) {
        if (*n < max - 1) dst[(*n)++] = '-';
        s = -s;
    }
    ip = s / 10000;
    fp = s % 10000;
    app_number(dst, max, n, (int)ip);
    if (*n < max - 1) dst[(*n)++] = '.';
    for (div = 1000; div >= 1; div /= 10) {
        int digit = (int)(fp / div);
        fp -= digit * div;
        if (*n < max - 1) dst[(*n)++] = (char)('0' + digit);
    }
    dst[*n] = 0;
}

static void app_b64(char *dst, int max, int *n, const uint8_t *data, int len)
{
    static const char alpha[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int i;
    for (i = 0; i < len; i += 3) {
        int rem = len - i, v = ((int)data[i] << 16) |
            (rem > 1 ? ((int)data[i + 1] << 8) : 0) | (rem > 2 ? (int)data[i + 2] : 0);
        char quad[4];
        quad[0] = alpha[(v >> 18) & 63];
        quad[1] = alpha[(v >> 12) & 63];
        quad[2] = rem > 1 ? alpha[(v >> 6) & 63] : '=';
        quad[3] = rem > 2 ? alpha[v & 63] : '=';
        {
            int q;
            for (q = 0; q < 4 && *n < max - 1; q++) dst[(*n)++] = quad[q];
        }
    }
    dst[*n] = 0;
}

/* Category choice, the first level of the preset browser: three rows
 * (factory + user counts), the selected one highlighted. */
static void draw_category_list(void)
{
    int i;
    char num[16];
    for (i = 0; i < PD_CAT_COUNT; i++) {
        int y = 82 + i * 54;
        int on = i == preset_category;
        int total = patch_category_count(i);
        int factory = 0;
        int prog;
        for (prog = 0; prog < patch_factory_count(); prog++)
            if (patch_factory_category(prog) == i) factory++;
        vg_round(16, y, 448, 44, 4, on ? C_GOLD : C_PANEL);
        vg_itoa(i + 1, num);
        vg_text(num, 28, y + 10, VG_MED, on ? C_BG : C_MUTED, VG_LEFT);
        vg_text(patch_category_name(i), 58, y + 10, VG_MED, on ? C_BG : C_CREAM, VG_LEFT);
        {
            int n = 0;
            char line[48];
            line[0] = 0;
            append_number(line, &n, total);
            append_text(line, &n, " patches · ");
            append_number(line, &n, factory);
            append_text(line, &n, " factory · ");
            append_number(line, &n, total - factory);
            append_text(line, &n, " yours");
            vg_text(line, 452, y + 14, VG_SMALL, on ? C_BG : C_MUTED, VG_RIGHT);
        }
        if (on) vg_circle(452.0f, (float)(y + 38), 3.0f, C_BG);
    }
    vg_text("DATA choose · ENTER open", 16, 238, VG_SMALL, C_MUTED, VG_LEFT);
}

/* Patches of the selected category (two columns of nine, windowed when
 * the category outgrows the page). User rows read in green. */
static void draw_preset_list(int cur)
{
    int i, count = patch_category_count(preset_category);
    char num[8];
    if (count <= 0) return;
    list_ensure_visible(cur);
    for (i = 0; i < 18; i++) {
        int nth = list_top + i;
        int idx, col, row, x, y, on, user;
        if (nth >= count) break;
        idx = patch_index_in_category(preset_category, nth);
        if (idx < 0) break;
        col = i / 9; row = i % 9;
        x = col ? 248 : 16;
        y = 76 + row * 19;
        on = idx == cur;
        user = patch_is_user(idx);
        vg_round(x, y, 216, 18, 3, on ? C_GOLD : C_PANEL);
        vg_itoa(nth + 1, num);
        vg_text(num, x + 6, y + 2, VG_SMALL, on ? C_BG : C_MUTED, VG_LEFT);
        vg_text(patch_name_of(idx), x + 34, y + 2, VG_SMALL,
                on ? C_BG : (user ? C_GREEN : C_CREAM), VG_LEFT);
        if (on) vg_circle((float)(x + 204), (float)(y + 9), 3.0f, C_BG);
    }
}

void vibe_on_draw(uint16_t *fb)
{
    int i, slot, playing, voices, level;
    int patchPos = -1, patchCatCount = 0;
    int focus;
    char val[4][24], line[80];

    media_step();
    /* Pad designer: entering the PADS page syncs the staging from the
       selected pad; leaving it commits any edits (see pad_edit_*). */
    if (last_ui_page != ui_page) {
        if (last_ui_page == UI_PADS) pad_edit_commit();
        if (ui_page == UI_PADS) pad_edit_sync();
        last_ui_page = ui_page;
    }
    {
        /* "physical-drummer-midi|<pad>|<note>|<vel>" - one per draw, so the
           Editor flashes the matching pad/key/GM cell for incoming MIDI
           and for demo/audition hits sounded in the audio flow. */
        static char midimsg[48];
        int posted = 0;
        if (g_midi_qr < g_midi_qw) {
            const MidiFlash *mf = &g_midi_q[g_midi_qr & (MFQ - 1)];
            int n = 0;
            midimsg[0] = 0;
            append_text(midimsg, &n, "physical-drummer-midi|");
            append_number(midimsg, &n, mf->pad);
            append_text(midimsg, &n, "|");
            append_number(midimsg, &n, mf->note);
            append_text(midimsg, &n, "|");
            append_number(midimsg, &n, mf->vel);
            if (vibe_editor_post((const uint8_t *)midimsg, n) >= 0) { g_midi_qr++; posted = 1; }
        }
        if (!posted) {
            uint32_t qw = __atomic_load_n(&g_demo_qw, __ATOMIC_ACQUIRE);
            if (g_demo_qr < qw) {
                const MidiFlash *mf = &g_demo_q[g_demo_qr & (MFQ - 1)];
                int n = 0;
                VIBE_ACQUIRE();
                midimsg[0] = 0;
                append_text(midimsg, &n, "physical-drummer-midi|");
                append_number(midimsg, &n, mf->pad);
                append_text(midimsg, &n, "|");
                append_number(midimsg, &n, mf->note);
                append_text(midimsg, &n, "|");
                append_number(midimsg, &n, mf->vel);
                if (vibe_editor_post((const uint8_t *)midimsg, n) >= 0)
                    __atomic_store_n(&g_demo_qr, g_demo_qr + 1, __ATOMIC_RELEASE);
            }
        }
    }
    if (status_pending) {
        int n = 0;
        status[0] = 0;
        append_text(status, &n, "physical-drummer|");
        append_number(status, &n, program_slot());
        append_text(status, &n, "|");
        append_text(status, &n, preset_name);
        append_text(status, &n, "|");
        append_number(status, &n, patch_current_index());
        append_text(status, &n, "|");
        append_number(status, &n, g_patchDirty ? 1 : 0);
        if (vibe_editor_post((const uint8_t *)status, n) >= 0) status_pending = 0;
    }
    if (patch_list_pending) {
        /* "physical-drummer-patches|cur=<idx>|dirty=<0/1>|users=<id>:<program>:<category>:<name>;<...>" */
        static char listmsg[4096];
        int n = 0, i, count = patch_count();
        listmsg[0] = 0;
        app_text(listmsg, (int)sizeof listmsg, &n, "physical-drummer-patches|cur=");
        app_number(listmsg, (int)sizeof listmsg, &n, patch_current_index());
        app_text(listmsg, (int)sizeof listmsg, &n, "|dirty=");
        app_number(listmsg, (int)sizeof listmsg, &n, g_patchDirty ? 1 : 0);
        app_text(listmsg, (int)sizeof listmsg, &n, "|users=");
        for (i = 0; i < count; i++) {
            if (!patch_is_user(i)) continue;
            app_number(listmsg, (int)sizeof listmsg, &n, patch_user_id_of(i));
            app_text(listmsg, (int)sizeof listmsg, &n, ":");
            app_number(listmsg, (int)sizeof listmsg, &n, patch_program_of(i));
            app_text(listmsg, (int)sizeof listmsg, &n, ":");
            app_number(listmsg, (int)sizeof listmsg, &n, patch_category_of(i));
            app_text(listmsg, (int)sizeof listmsg, &n, ":");
            app_text(listmsg, (int)sizeof listmsg, &n, patch_name_of(i));
            app_text(listmsg, (int)sizeof listmsg, &n, ";");
        }
        if (vibe_editor_post((const uint8_t *)listmsg, n) >= 0) patch_list_pending = 0;
    }
    if (pad_list_pending) {
        /* "physical-drummer-pads|cur=<idx>|pads=<kind>:<freq>:<p1>:<p2>:<pan>:<gain>:
            <shape>:<material>:<w>:<h>:<d>:<wall>:<tension>:<damping>:<strike>:<wires>:
            <cymProfile>:<cymMaterial>:<diam>:<thick>:<bell>:<wash>:<cymStrike>;..."
           The Editor seeds its pad grid and designers from this, so a loaded
           copy shows its own pads - not its factory base's. */
        static char padmsg[4096];
        int n = 0, pad, prog = program_slot();
        padmsg[0] = 0;
        app_text(padmsg, (int)sizeof padmsg, &n, "physical-drummer-pads|cur=");
        app_number(padmsg, (int)sizeof padmsg, &n, patch_current_index());
        app_text(padmsg, (int)sizeof padmsg, &n, "|pads=");
        for (pad = 0; pad < PD_PATCH_SLOTS; pad++) {
            PDDesignSlot ds;
            physical_drummer_design_get(prog, pad, &ds);
            if (pad) app_text(padmsg, (int)sizeof padmsg, &n, ";");
            app_number(padmsg, (int)sizeof padmsg, &n, ds.kind);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.freq);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.p1);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.p2);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.pan);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.gain);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_number(padmsg, (int)sizeof padmsg, &n, (int)ds.geo.shape);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_number(padmsg, (int)sizeof padmsg, &n, (int)ds.geo.material);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.geo.width);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.geo.height);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.geo.depth);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.geo.wallThickness);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.geo.tension);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.geo.damping);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.geo.strikePos);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.geo.wires);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_number(padmsg, (int)sizeof padmsg, &n, ds.cym.profile);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_number(padmsg, (int)sizeof padmsg, &n, ds.cym.material);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.cym.diameter);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.cym.thickness);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.cym.bell);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.cym.wash);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.cym.strike);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_text(padmsg, (int)sizeof padmsg, &n, g_padNames[prog][pad]);
            app_text(padmsg, (int)sizeof padmsg, &n, ":");
            app_float(padmsg, (int)sizeof padmsg, &n, ds.ens);
        }
        if (vibe_editor_post((const uint8_t *)padmsg, n) >= 0) pad_list_pending = 0;
    }
    if (file_post_pending) {
        /* "physical-drummer-file|<name>|<base64 PDPatch bytes>" - the
           Editor downloads this as <name>.pd (the same bytes the media
           export writes to a file). */
        static char filemsg[4096];
        int n = 0;
        filemsg[0] = 0;
        app_text(filemsg, (int)sizeof filemsg, &n, "physical-drummer-file|");
        app_text(filemsg, (int)sizeof filemsg, &n, export_name);
        app_text(filemsg, (int)sizeof filemsg, &n, "|");
        app_b64(filemsg, (int)sizeof filemsg, &n, (const uint8_t *)&post_patch, (int)sizeof post_patch);
        if (vibe_editor_post((const uint8_t *)filemsg, n) >= 0) file_post_pending = 0;
    }
    if (media_done_pending) {
        int sent = media_done_ok
            ? vibe_editor_post((const uint8_t *)"physical-drummer-export|ok", (int)sizeof("physical-drummer-export|ok") - 1)
            : vibe_editor_post((const uint8_t *)"physical-drummer-export|failed", (int)sizeof("physical-drummer-export|failed") - 1);
        if (sent >= 0) media_done_pending = 0;
    }

    vg_begin(fb);
    if (help) {
        vg_clear(C_BG);
        vf_begin();
        vf_enable(0);
        vf_end(C_GOLD);
        vg_controls("Physical Drummer -- CONTROLS", HELP, HELP_PAIRS);
        return;
    }

    slot = program_slot();
    patchCatCount = patch_category_count(preset_category);
    for (i = 0; i < patchCatCount; i++)
        if (patch_index_in_category(preset_category, i) == patch_current_index()) { patchPos = i; break; }
    playing = aget(&demo_playing);
    voices = aget(&voices_x1);
    focus = ui_page != UI_PRESETS;
    vf_enable(focus);
    if (focus) vf_begin();

    vg_clear(C_BG);
    vg_rect(0, 0, 480, 4, C_GOLD);
    vg_text("PHYSICAL DRUMMER", 10, 7, VG_BOLD, C_CREAM, VG_LEFT);
    if (action_msg[0]) vg_text(action_msg, 362, 9, VG_SMALL, C_GOLD, VG_RIGHT);
    vg_text(PAGE_NAMES[ui_page], 470, 4, VG_MED, C_GOLD, VG_RIGHT);

    {
        int n = 0;
        line[0] = 0;
        append_text(line, &n, preset_name);
        if (g_patchDirty) append_text(line, &n, " [Modified]");
        if (pd_is_pad_preset(slot)) append_text(line, &n, "  ·  16 PADS");
        else append_text(line, &n, "  ·  KEYBOARD");
        vg_text(line, 10, 25, VG_SMALL, C_MUTED, VG_LEFT);
    }
    if (ui_page == UI_PRESETS) {
        int n = 0;
        line[0] = 0;
        if (!preset_browse) {
            append_text(line, &n, patch_category_name(preset_category));
            append_text(line, &n, " · ");
            append_number(line, &n, patchCatCount);
        } else if (patchPos >= 0) {
            append_text(line, &n, "PATCH ");
            append_number(line, &n, patchPos + 1);
            append_text(line, &n, " / ");
            append_number(line, &n, patchCatCount);
        } else {
            append_text(line, &n, patch_category_name(preset_category));
            append_text(line, &n, " · ");
            append_number(line, &n, patchCatCount);
        }
        vg_text(line, 470, 25, VG_SMALL, C_MUTED, VG_RIGHT);
    } else if (playing) {
        vg_text("DEMO", 470, 25, VG_SMALL, C_GOLD, VG_RIGHT);
    } else {
        int n = 0;
        line[0] = 0;
        append_text(line, &n, "V ");
        append_number(line, &n, voices);
        vg_text(line, 470, 25, VG_SMALL, C_MUTED, VG_RIGHT);
    }

    for (i = 0; i < UI_N; i++) {
        int tw = 480 / UI_N;
        int x = i * tw;
        int on = i == ui_page;
        vg_round(x + 1, 42, tw - 2, 26, 4, on ? TAB_COLOR[i] : C_PANEL);
        vg_text(PAGE_NAMES[i], x + tw / 2, 47, VG_SMALL, on ? C_BG : C_MUTED, VG_CENTER);
    }

    if (ui_page == UI_PRESETS) {
        if (preset_browse) draw_preset_list(patch_current_index());
        else draw_category_list();
    } else {
        for (i = 0; i < 4; i++)
            draw_value_card(page_param(ui_page, i), 8, 76 + i * 44, 464, 40, TAB_COLOR[ui_page]);
    }

    vg_round(8, 250, 464, 8, 3, C_PANEL);
    level = aget(&meter_x1000);
    if (level > 0) {
        int w = level * 460 / 1000;
        if (w < 1) w = 1;
        if (w > 460) w = 460;
        vg_rect(10, 252, w, 4, level > 950 ? C_RED : C_GREEN);
    }

    draw_small_button(8, 260, 84, 18, playing ? "STOP" : "DEMO");
    draw_small_button(98, 260, 84, 18, "PANIC");
    draw_small_button(188, 260, 84, 18, "SAVE");
    draw_small_button(278, 260, 94, 18, "< PREV");
    draw_small_button(378, 260, 94, 18, "NEXT >");

    for (i = 0; i < 6; i++)
        vg_text(F_LABELS[i], 8 + i * 79, 282, VG_SMALL, C_MUTED, VG_LEFT);
    for (i = 0; i < 6; i++) {
        int on = i == ui_page;
        int x = 4 + i * 79;
        vg_round(x, 300, 76, 14, 3, on ? TAB_COLOR[i] : C_PANEL);
        vg_text(PAGE_NAMES[i], x + 38, 301, VG_SMALL, on ? C_BG : C_MUTED, VG_CENTER);
    }

    if (focus) {
        if (ui_page != UI_PRESETS) {
            for (i = 0; i < 4; i++) {
                int id = page_param(ui_page, i);
                vf_value(id, 8, 76 + i * 44, 464, 40, &ui_vals[id],
                         PARAMS[id].min, PARAMS[id].max, param_step(id));
            }
        }
        vf_button(900, 8, 260, 84, 18);
        vf_button(901, 98, 260, 84, 18);
        vf_button(902, 188, 260, 84, 18);
        vf_button(903, 278, 260, 94, 18);
        vf_button(904, 378, 260, 94, 18);
        for (i = 0; i < 6; i++) vf_key(VB_F1 + i, 8 + i * 79, 280, 76, 16);
        for (i = 0; i < 6; i++) vf_key(VB_K1 + i, 4 + i * 79, 298, 76, 16);
        vf_end(TAB_COLOR[ui_page]);
    }

    if (ui_page != UI_PRESETS) {
        for (i = 0; i < 4; i++) {
            int id = page_param(ui_page, i);
            float lo = PARAMS[id].min, hi = PARAMS[id].max;
            float t = hi > lo ? (ui_vals[id] - lo) / (hi - lo) : 0.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            vibe_led_ring(VE_1 + i, t, lo < 0.0f && hi > 0.0f);
        }
    } else {
        for (i = 0; i < 4; i++) vibe_led_ring(VE_1 + i, 0.0f, 0);
        vibe_led_ring(VE_DATA, preset_browse
            ? (patchCatCount > 1 && patchPos >= 0 ? (float)patchPos / (float)(patchCatCount - 1) : 0.0f)
            : (float)preset_category / (float)(PD_CAT_COUNT - 1), 0);
    }
    vibe_led_ring(VE_A, (float)ui_page / (float)(UI_N - 1), 0);
    vibe_led_ring(VE_B, !preset_browse && ui_page == UI_PRESETS
        ? (float)preset_category / (float)(PD_CAT_COUNT - 1)
        : (patchCatCount > 1 && patchPos >= 0 ? (float)patchPos / (float)(patchCatCount - 1) : 0.0f), 0);

    for (i = 0; i < 16; i++) {
        int fl = aget(&g_pad_flash[i]);
        int held = aget(&g_pad_hit[i]);
        float lvl = held ? 0.9f : (fl > 0 ? 0.35f + 0.55f * ((float)fl / 10.0f) : 0.05f);
        uint32_t col = lvl > 0.06f ? PAD_FLASH_COLOR[i]
                                   : (pd_is_pad_preset(slot) ? C_GOLD : C_ICE);
        vibe_led_pad(i, col, lvl);
        if (fl > 0) aset(&g_pad_flash[i], fl - 1);
    }
    for (i = 0; i < 6; i++)
        vibe_led_button(VB_F1 + i, C_GOLD, i == 2 && playing ? 0.85f : 0.10f);
    for (i = 0; i < 6; i++)
        vibe_led_button(VB_K1 + i, TAB_COLOR[i], i == ui_page ? 0.85f : 0.08f);

    for (i = 0; i < 6; i++) vibe_label(VB_F1 + i, i == 2 && playing ? "STOP" : F_LABELS[i]);
    for (i = 0; i < 6; i++) vibe_label(VB_K1 + i, PAGE_NAMES[i]);
    vibe_link_page(PAGE_NAMES[ui_page]);
    if (ui_page == UI_PRESETS) {
        const char *what = preset_browse ? preset_name : patch_category_name(preset_category);
        vibe_link_encoder(VE_DATA, "Preset", what);
        vibe_link_encoder(VE_B, "Preset", what);
    } else {
        for (i = 0; i < 4; i++) {
            int id = page_param(ui_page, i);
            format_value(id, val[i]);
            vibe_link_encoder(VE_1 + i, PARAMS[id].name, val[i]);
        }
        vibe_link_encoder(VE_B, "Preset", preset_name);
    }
    vibe_link_encoder(VE_A, "Page", PAGE_NAMES[ui_page]);
}
