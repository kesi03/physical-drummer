/*
 * patch_migration.c - version steps for the PDPatch file format.
 *
 * Loading logic (patch_manager.c):
 *   if (patch.version > PD_PATCH_VERSION) reject;
 *   if (patch.version < PD_PATCH_VERSION) patch_migrate(&patch);
 *
 * Version history:
 *   0  never shipped (pre-versioning sketches only)
 *   1  magic, uuid[16], name[48], program, ctrl[12], master, octave,
 *      slots[16], geo[16], cym[16], checksum
 *   2  + category (PD_CAT_*) appended before the checksum, so a v1 file
 *      zero-pads into the v2 layout with every v1 field at its old
 *      offset (the v1 checksum lands in the category slot and is
 *      overwritten by the migration step below)
 *   3  + padNames[16][24] (custom pad titles) appended after category,
 *      before the checksum; a v2 file zero-pads the same way (its
 *      checksum lands in padNames[0] and is cleared by the step below)
 *   4  + ens[16] (per-pad ensemble amounts) appended after padNames,
 *      before the checksum; a v3 file zero-pads the same way
 *
 * A future version adds its step here (fill the new fields with the
 * old sound's sensible defaults, then stamp the new version) and the
 * checksum is re-sealed by the manager after migration - older files
 * carry no valid checksum for the new layout, so the manager only
 * verifies it when the file already is the current version.
 */
#include "patch_migration.h"
#include "pd_math.h"

int patch_migrate(PDPatch *p)
{
    if (!p) return -1;
    if (p->magic != PD_PATCH_MAGIC) return -1;
    if (p->version > PD_PATCH_VERSION) return -1;

    while (p->version < PD_PATCH_VERSION)
    {
        switch (p->version)
        {
        case 0:
            /* v0 -> v1: same fields, the versioning itself is new.
               Anything beyond a short v0 file is zero-filled by the
               reader and range-cleaned by the manager. */
            p->version = 1;
            break;
        case 1:
            /* v1 -> v2: categories arrive; an old patch starts in its
               base program's category. */
            p->category = patch_factory_category(p->program);
            p->version = 2;
            break;
        case 2:
            /* v2 -> v3: custom pad titles arrive (empty = derived name);
               clear the whole block (the old checksum landed in it). */
            pd_zero(p->padNames, (int)sizeof p->padNames);
            p->version = 3;
            break;
        case 3:
            /* v3 -> v4: ensemble amounts arrive (0 = one player). */
            pd_zero(p->ens, (int)sizeof p->ens);
            p->version = 4;
            break;
        default:
            return -1;
        }
    }
    return 0;
}
