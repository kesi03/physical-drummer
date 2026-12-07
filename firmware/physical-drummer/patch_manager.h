#ifndef PD_PATCH_MANAGER_H
#define PD_PATCH_MANAGER_H

/*
 * patch_manager.h - persistent patches on top of the Vibe store.
 *
 * Two kinds of patch share one index space (the order the device list,
 * DATA / ENC B stepping and the Editor use):
 *
 *   0 .. PD_PRESET_COUNT-1   factory patches (compiled in, read-only)
 *   PD_PRESET_COUNT ..       user patches, in file-id order
 *
 * A factory patch is the program's PD_DEFAULTS control set on top of the
 * factory pad tables. A user patch is a PDPatch in the Vibe store
 * ("patches/user_NNN.pd") holding everything a working copy can change:
 * the base program, the twelve control values, master and octave, and the
 * 16 designed pad slots with their drum / cymbal geometry. Patch data
 * never lives in the firmware image, so user patches survive firmware
 * updates untouched (factory patches may change between releases).
 *
 * This header is data + store only. Applying a patch to the engine and
 * the parameters (and capturing the working state into one) lives in
 * main.c, because the engine state lives there; this TU deliberately
 * does not include physical_drummer_impl.h (its static state must exist
 * once). patch_manager.c is compiled as its own translation unit, like
 * main.c - sdk build.sh compiles every .c file in the firmware folder.
 *
 * The on-disk format is self-contained (no pointers: PDStoredInstr is the
 * plain-data form of PDInstr) so it can be exported later through
 * vibe_media_create / append / close, and imported back the same way.
 */
#include <stdint.h>

#include "pd_geometry.h"
#include "physical_drummer.h"

#define PD_PATCH_MAGIC   0x50445044u   /* 'PD' 'P' 'D' */
#define PD_PATCH_VERSION 4
#define PD_PATCH_NAME_MAX 48           /* including the NUL */
#define PD_PAD_NAME_MAX 24             /* per-pad custom titles, incl. NUL; "" = none */
#define PD_PATCH_SLOTS   16
#define PD_MAX_USER_PATCHES 64

/* Patch categories: the preset menu chooses a category first, then a
 * patch in it. Factory patches take their program's category; a user
 * patch stores its own (copied from its source, movable afterwards). */
enum
{
    PD_CAT_DRUMS = 0,
    PD_CAT_PERCUSSION,
    PD_CAT_KEYS,
    PD_CAT_COUNT
};

/* A designed pad without the engine's pointers: on load the manager /
 * firmware re-points kind 16 / 17 slots at the patch's geo[] / cym[]. */
typedef struct
{
    uint8_t kind;                      /* PDKind in physical_drummer_impl.h; 0 = factory pad */
    float freq, p1, p2, pan, gain;     /* gain 0 is stored as 1 by capture (engine: 0 = 1.0) */
} PDStoredInstr;

/*
 * The patch file. Field order is the file order; checksum covers every
 * other field (see patch_checksum in patch_manager.c).
 *
 * ctrl[12] is physical_drummer_ctrl in PD_DEFAULTS order:
 *   brightness decay hardness body body_q metallic humanize
 *   reverb space width tune transpose
 */
typedef struct
{
    uint32_t magic;                    /* PD_PATCH_MAGIC */
    uint32_t version;                  /* PD_PATCH_VERSION */
    uint8_t  uuid[16];                 /* permanent per patch (see patch_manager.c) */
    char     name[PD_PATCH_NAME_MAX];
    int32_t  program;                  /* base factory program, 0..PD_PRESET_COUNT-1 */
    float    ctrl[12];
    float    master;
    float    octave;
    PDStoredInstr   slots[PD_PATCH_SLOTS];
    PDGeometry      geo[PD_PATCH_SLOTS];
    PDCymGeometry   cym[PD_PATCH_SLOTS];
    int32_t  category;                 /* PD_CAT_* (appended in v2, before checksum) */
    char     padNames[PD_PATCH_SLOTS][PD_PAD_NAME_MAX];  /* custom pad titles (v3); "" = derived name */
    float    ens[PD_PATCH_SLOTS];      /* per-pad ensemble amount 0..1 (v4; 0 = one player) */
    uint32_t checksum;                 /* FNV-1a over all fields above */
} PDPatch;

/* Scan the store and build the user-patch index. Call once from
 * vibe_on_init, before patch_restore_last() (main.c). */
void patch_manager_init(void);

/* Index space helpers. Bad indexes: counts use the live tables,
 * patch_is_user returns 0, the *_of helpers return -1 / "". */
int  patch_factory_count(void);        /* PD_PRESET_COUNT */
int  patch_user_count(void);
int  patch_count(void);                /* factory + user */
int  patch_is_user(int index);
int  patch_program_of(int index);      /* base factory program */
int  patch_user_id_of(int index);      /* file number (user_014 -> 14), -1 for factory */
int  patch_index_of_user_id(int id);   /* -1 if there is no such user patch */
const char *patch_name_of(int index);  /* factory name or the cached user name */

/* Categories. patch_category_of: factory = its program's category,
 * user = the stored one. patch_index_in_category walks the unified
 * order restricted to one category (nth = 0..count-1). */
int  patch_factory_category(int program);
const char *patch_category_name(int category);   /* "" for a bad category */
int  patch_category_of(int index);
int  patch_category_count(int category);
int  patch_index_in_category(int category, int nth);

/* Read one patch (factory patches are synthesised from the factory
 * tables; user patches are read, checksum-verified, migrated and
 * range-cleaned). 0 = ok, -1 = no such patch / corrupt / too new. */
int  patch_read(int index, PDPatch *out);

/* Write a user patch over its own file (index must be a user patch).
 * Seals the checksum and refreshes the cached name. 0 = ok. */
int  patch_write(int index, PDPatch *p);

/* Create a user patch from *p (its name is sanitised; a zero uuid is
 * generated). On success returns the new unified index, -1 if the
 * library is full or the store write fails. */
int  patch_create(PDPatch *p);

/* Import a patch file's bytes (a media file or an Editor upload):
 * parsed, migrated and cleaned like a store read, then added as a new
 * user patch keeping its name, category and uuid (a taken name gets
 * "<name> Copy[, N]"). -1 = bad size / corrupt / too new / library full. */
int  patch_import_bytes(const uint8_t *data, int len);

/* Rename a user patch. Only the name (and checksum) changes: the patch
 * contents are rewritten byte for byte otherwise. Factory: -1. */
int  patch_rename(int index, const char *name);

/* Move a user patch to another category (contents otherwise unchanged).
 * Factory: -1 (their category comes from the program). */
int  patch_set_category(int index, int category);

/* Duplicate a patch as a new user patch named "<name> Copy",
 * "<name> Copy 2", ... If src is not NULL it is duplicated instead of
 * the stored patch (main.c passes the working state when duplicating
 * the patch that is currently loaded and dirty). Returns the new
 * index or -1. The duplicate always gets a fresh uuid. */
int  patch_duplicate(int index, const PDPatch *src);

/* Delete a user patch file (vibe_store_delete). Factory: -1.
 * If the deleted patch was current, the current index becomes -1 and
 * the caller must load a fallback and call patch_set_current(). */
int  patch_delete_patch(int index);

/* The patch the firmware considers loaded, and its persistence.
 * patch_last_index() parses meta/current_patch.txt without touching
 * the current state (-1 = no usable reference). patch_set_current()
 * remembers the index and writes the reference file:
 *   factory:<slug>     e.g. factory:rock
 *   user:user_014      (the file stem of the user patch) */
int  patch_current_index(void);
int  patch_last_index(void);
int  patch_set_current(int index);

/* Names: patch_sanitize_name copies src into dst (<= max incl. NUL),
 * keeping printable ASCII except the list separators '|' and ';',
 * falling back when nothing usable remains. patch_unique_copy_name
 * builds the "<base> Copy[, N]" name used by duplicate / Save As,
 * against every factory and user name. */
void patch_sanitize_name(char *dst, int max, const char *src, const char *fallback);
void patch_unique_copy_name(const char *base, char *dst, int max);

/* Checksum helpers (also used by the host test). */
uint32_t patch_checksum(const PDPatch *p);
int      patch_seal(PDPatch *p);       /* stamps magic/version/checksum */

#endif
