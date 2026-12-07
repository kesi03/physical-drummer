/*
 * patch_manager.c - the persistent patch library (see patch_manager.h).
 *
 * Storage layout in the Vibe store (per firmware, survives updates):
 *   patches/user_001.pd ...   user patches (PDPatch, PD_PATCH_VERSION)
 *   meta/current_patch.txt    last loaded patch: "factory:<slug>" or
 *                             "user:user_NNN"
 *
 * Factory patches are synthesised here from presets.h; the working
 * state (parameters + engine slots) is captured/applied in main.c.
 */
#include "vibe.h"

#include "patch_manager.h"
#include "patch_migration.h"
#include "presets.h"
#include "pd_math.h"

/* Mirrors P_MASTER's default in main.c (the master parameter). */
#define PM_FACTORY_MASTER 0.90f
#define PM_ID_MAX 512

static const char *const PM_FACTORY_SLUGS[PD_PRESET_COUNT] =
{
    "rock", "jazz", "brush", "latin", "wood", "metal", "salsa",
    "orchestral", "steel-drum", "handpan", "tongue-drum", "marimba",
    "vibraphone", "tubular-bells", "glockenspiel", "xylophone", "folk"
};

static int      g_userIds[PD_MAX_USER_PATCHES];
static int32_t  g_userProgs[PD_MAX_USER_PATCHES];
static int32_t  g_userCats[PD_MAX_USER_PATCHES];
static char     g_userNames[PD_MAX_USER_PATCHES][PD_PATCH_NAME_MAX];
static int      g_userCount;
static uint8_t  g_present[PM_ID_MAX / 8 + 1];   /* file ids that exist on disk */
static int      g_current = -1;
static uint32_t g_uuidCounter = 1;

/* ---- small string helpers (no libc on the target) ---------------------- */

static int pm_len(const char *s) { int n = 0; while (s && s[n]) n++; return n; }

static int pm_starts(const char *s, const char *prefix)
{
    int i = 0;
    while (prefix[i]) { if (!s || s[i] != prefix[i]) return 0; i++; }
    return 1;
}

static int pm_ends(const char *s, const char *suffix)
{
    int n = pm_len(s), m = pm_len(suffix);
    int i;
    if (n < m) return 0;
    for (i = 0; i < m; i++) if (s[n - m + i] != suffix[i]) return 0;
    return 1;
}

static void pm_copy(char *dst, int max, const char *src)
{
    int i = 0;
    if (max < 1) return;
    while (src && src[i] && i < max - 1) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

/* append src to dst[*n], dst is max bytes including the NUL */
static void pm_append(char *dst, int max, int *n, const char *src)
{
    int i = 0;
    while (src && src[i] && *n < max - 1) dst[(*n)++] = src[i++];
    dst[*n] = 0;
}

static void pm_append_int(char *dst, int max, int *n, int v)
{
    char tmp[12];
    int i = 0, neg = v < 0;
    unsigned int x = neg ? (unsigned int)(-v) : (unsigned int)v;
    if (x == 0) tmp[i++] = '0';
    while (x) { tmp[i++] = (char)('0' + x % 10); x /= 10; }
    if (neg) dst[(*n)++] = '-';
    while (i > 0 && *n < max - 1) dst[(*n)++] = tmp[--i];
    dst[*n] = 0;
}

static void pm_path(char *buf, int max, int id)
{
    static const char pre[] = "patches/user_";
    int n = 0;
    buf[0] = 0;
    pm_append(buf, max, &n, pre);
    if (id < 100) pm_append(buf, max, &n, "0");
    if (id < 10) pm_append(buf, max, &n, "0");
    pm_append_int(buf, max, &n, id);
    pm_append(buf, max, &n, ".pd");
}

static int pm_present(int id)
{
    if (id < 1 || id > PM_ID_MAX) return 0;
    return (g_present[id >> 3] >> (id & 7)) & 1;
}

static void pm_set_present(int id, int on)
{
    if (id < 1 || id > PM_ID_MAX) return;
    if (on) g_present[id >> 3] |= (uint8_t)(1u << (id & 7));
    else g_present[id >> 3] &= (uint8_t)~(1u << (id & 7));
}

/* ---- names -------------------------------------------------------------- */

void patch_sanitize_name(char *dst, int max, const char *src, const char *fallback)
{
    int i = 0;
    if (max < 1) return;
    while (src && src[i] && i < max - 1)
    {
        unsigned char c = (unsigned char)src[i];
        if ((c < ' ' && c != '\t') || c == '|' || c == ';') c = '-';
        else if (c == '\t') c = ' ';
        dst[i] = (char)c;
        i++;
    }
    while (i > 0 && dst[i - 1] == ' ') i--;       /* trim trailing spaces */
    dst[i] = 0;
    if (i == 0 && fallback && fallback[0])
    {
        patch_sanitize_name(dst, max, fallback, "User Patch");
        return;
    }
    if (i == 0) pm_copy(dst, max, "User Patch");
}

static int pm_name_taken(const char *name)
{
    int i;
    for (i = 0; i < (int)PD_PRESET_COUNT; i++)
        if (!pm_len(name) || pm_len(PD_PROGRAM_NAMES[i]) == pm_len(name))
        {
            int j, eq = 1;
            if (pm_len(PD_PROGRAM_NAMES[i]) != pm_len(name)) continue;
            for (j = 0; name[j]; j++) if (PD_PROGRAM_NAMES[i][j] != name[j]) { eq = 0; break; }
            if (eq) return 1;
        }
    for (i = 0; i < g_userCount; i++)
    {
        int j, eq = 1;
        if (pm_len(g_userNames[i]) != pm_len(name)) continue;
        for (j = 0; name[j]; j++) if (g_userNames[i][j] != name[j]) { eq = 0; break; }
        if (eq) return 1;
    }
    return 0;
}

void patch_unique_copy_name(const char *base, char *dst, int max)
{
    char clean[PD_PATCH_NAME_MAX];
    int attempt;
    patch_sanitize_name(clean, sizeof clean, base, "Patch");
    for (attempt = 0; attempt < 200; attempt++)
    {
        char suffix[16];
        int n = 0, i = 0;
        suffix[0] = 0;
        pm_append(suffix, (int)sizeof suffix, &n, " Copy");
        if (attempt > 0) {
            pm_append(suffix, (int)sizeof suffix, &n, " ");
            pm_append_int(suffix, (int)sizeof suffix, &n, attempt + 1);
        }
        /* keep the base short enough for the suffix */
        while (clean[i] && i < max - 1 - pm_len(suffix)) { dst[i] = clean[i]; i++; }
        dst[i] = 0;
        pm_append(dst, max, &i, suffix);
        if (!pm_name_taken(dst)) return;
    }
    pm_copy(dst, max, "Patch Copy");
}

/* ---- checksum / sealing -------------------------------------------------- */

static uint32_t pm_hash_u32(uint32_t h, uint32_t v)
{
    int i;
    for (i = 0; i < 4; i++) { h ^= (v >> (8 * i)) & 0xFFu; h *= 16777619u; }
    return h;
}

static uint32_t pm_hash_f32(uint32_t h, float f)
{
    union { float f; uint32_t u; } cv;
    cv.f = f;
    return pm_hash_u32(h, cv.u);
}

uint32_t patch_checksum(const PDPatch *p)
{
    uint32_t h = 2166136261u;
    int i;
    if (!p) return 0;
    h = pm_hash_u32(h, p->magic);
    h = pm_hash_u32(h, p->version);
    for (i = 0; i < 16; i++) { h ^= p->uuid[i]; h *= 16777619u; }
    for (i = 0; i < PD_PATCH_NAME_MAX; i++) { h ^= (uint8_t)p->name[i]; h *= 16777619u; }
    h = pm_hash_u32(h, (uint32_t)p->program);
    for (i = 0; i < 12; i++) h = pm_hash_f32(h, p->ctrl[i]);
    h = pm_hash_f32(h, p->master);
    h = pm_hash_f32(h, p->octave);
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        h ^= p->slots[i].kind; h *= 16777619u;
        h = pm_hash_f32(h, p->slots[i].freq);
        h = pm_hash_f32(h, p->slots[i].p1);
        h = pm_hash_f32(h, p->slots[i].p2);
        h = pm_hash_f32(h, p->slots[i].pan);
        h = pm_hash_f32(h, p->slots[i].gain);
        h = pm_hash_u32(h, (uint32_t)p->geo[i].shape);
        h = pm_hash_u32(h, (uint32_t)p->geo[i].material);
        h = pm_hash_f32(h, p->geo[i].width);
        h = pm_hash_f32(h, p->geo[i].height);
        h = pm_hash_f32(h, p->geo[i].depth);
        h = pm_hash_f32(h, p->geo[i].wallThickness);
        h = pm_hash_f32(h, p->geo[i].tension);
        h = pm_hash_f32(h, p->geo[i].damping);
        h = pm_hash_f32(h, p->geo[i].strikePos);
        h = pm_hash_f32(h, p->geo[i].wires);
        h = pm_hash_u32(h, (uint32_t)p->cym[i].profile);
        h = pm_hash_u32(h, (uint32_t)p->cym[i].material);
        h = pm_hash_f32(h, p->cym[i].diameter);
        h = pm_hash_f32(h, p->cym[i].thickness);
        h = pm_hash_f32(h, p->cym[i].bell);
        h = pm_hash_f32(h, p->cym[i].wash);
        h = pm_hash_f32(h, p->cym[i].strike);
    }
    h = pm_hash_u32(h, (uint32_t)p->category);
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        int j;
        for (j = 0; j < PD_PAD_NAME_MAX; j++) { h ^= (uint8_t)p->padNames[i][j]; h *= 16777619u; }
    }
    for (i = 0; i < PD_PATCH_SLOTS; i++) h = pm_hash_f32(h, p->ens[i]);
    return h;
}

int patch_seal(PDPatch *p)
{
    if (!p) return -1;
    p->magic = PD_PATCH_MAGIC;
    p->version = PD_PATCH_VERSION;
    p->checksum = patch_checksum(p);
    return 0;
}

/* v1 uuid: derived from the slot id, the name and a counter seeded at
 * scan time from the highest existing id, so ids are never reused for a
 * different patch on this device and duplicates differ. (A future
 * shared library may want random uuids; nothing here assumes more
 * than "stable per patch, different per patch".) */
static void pm_make_uuid(PDPatch *p, int id)
{
    uint32_t h = 2166136261u ^ (uint32_t)id * 2654435761u ^ (g_uuidCounter++ * 40503u);
    int i;
    const char *s = p->name;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    h ^= (uint32_t)p->program * 31u;
    for (i = 0; i < 12; i++) h = pm_hash_f32(h, p->ctrl[i]);
    for (i = 0; i < 16; i++)
    {
        h ^= h << 13; h ^= h >> 17; h ^= h << 5;
        p->uuid[i] = (uint8_t)(h >> ((i & 3) * 8));
    }
    p->uuid[0] = 'P';
    p->uuid[1] = 'D';
}

static int pm_uuid_empty(const PDPatch *p)
{
    int i;
    for (i = 0; i < 16; i++) if (p->uuid[i]) return 0;
    return 1;
}

/* ---- validation (after migration) ---------------------------------------- */

static float pm_clean_f(float v, float lo, float hi, float def)
{
    if (v != v) return def;                    /* NaN */
    return pd_clampf(v, lo, hi);
}

static void pm_clean_patch(PDPatch *p)
{
    int i;
    if (p->program < 0 || p->program >= PD_PRESET_COUNT) p->program = 0;
    if (p->category < 0 || p->category >= PD_CAT_COUNT)
        p->category = patch_factory_category(p->program);
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        char *nm = p->padNames[i];
        int j, last = 0;
        for (j = 0; j < PD_PAD_NAME_MAX; j++)
        {
            unsigned char c = (unsigned char)nm[j];
            if (c == 0) break;
            if (c < ' ' || c == ':' || c == ';' || c == '|') c = (c == '\t') ? ' ' : '-';
            nm[j] = (char)c;
            if (c != ' ') last = j + 1;
        }
        if (j >= PD_PAD_NAME_MAX) nm[PD_PAD_NAME_MAX - 1] = 0;
        else nm[j] = 0;
        nm[last] = 0;   /* trim trailing spaces (last is the first NUL's index when empty) */
        if (last == 0) nm[0] = 0;
    }
    patch_sanitize_name(p->name, PD_PATCH_NAME_MAX, p->name,
                        PD_PROGRAM_NAMES[p->program]);
    for (i = 0; i < 10; i++) p->ctrl[i] = pm_clean_f(p->ctrl[i], 0.0f, 1.0f, 0.5f);
    p->ctrl[10] = pm_clean_f(p->ctrl[10], -12.0f, 12.0f, 0.0f);
    p->ctrl[11] = pm_clean_f(p->ctrl[11], -12.0f, 12.0f, 0.0f);
    p->master = pm_clean_f(p->master, 0.0f, 1.5f, PM_FACTORY_MASTER);
    {
        float o = pm_clean_f(p->octave, -2.0f, 2.0f, 0.0f);
        p->octave = (float)((int)(o + (o >= 0.0f ? 0.5f : -0.5f)));
    }
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        PDStoredInstr *s = &p->slots[i];
        if (s->kind > 17) s->kind = 0;
        if (!s->kind)
        {
            /* factory pad: canonical zeros, so a captured working copy
               compares equal to the file it was loaded from */
            s->freq = s->p1 = s->p2 = s->pan = 0.0f;
            s->gain = 1.0f;
        }
        else
        {
            s->freq = pm_clean_f(s->freq, 20.0f, 12000.0f, 440.0f);
            s->p1 = pm_clean_f(s->p1, -1000.0f, 1000.0f, 0.0f);
            s->p2 = pm_clean_f(s->p2, -1000.0f, 1000.0f, 0.0f);
            s->pan = pm_clean_f(s->pan, -1.0f, 1.0f, 0.0f);
            s->gain = pm_clean_f(s->gain, 0.05f, 2.0f, 1.0f);
        }
        if (s->kind == 16) p->geo[i] = pd_geom_clean(&p->geo[i]);
        else pd_zero(&p->geo[i], (int)sizeof p->geo[i]);
        if (s->kind == 17) p->cym[i] = pd_cym_clean(&p->cym[i]);
        else pd_zero(&p->cym[i], (int)sizeof p->cym[i]);
        p->ens[i] = s->kind ? pm_clean_f(p->ens[i], 0.0f, 1.0f, 0.0f) : 0.0f;
    }
}

/* ---- reading -------------------------------------------------------------- */

/* Parse patch bytes from anywhere (store file, media file, Editor
   upload): checksum-verify current-version files, migrate older ones,
   range-clean. Shared by store reads and file import. */
static int pm_parse_patch(const uint8_t *data, int n, PDPatch *out)
{
    int i, want_checksum;
    if (!data || !out || n < 16) return -1;             /* header incomplete */
    pd_zero(out, (int)sizeof *out);
    if (n > (int)sizeof *out) n = (int)sizeof *out;
    for (i = 0; i < n; i++) ((uint8_t *)out)[i] = data[i];
    want_checksum = (out->version == PD_PATCH_VERSION && n == (int)sizeof *out);
    if (want_checksum && patch_checksum(out) != out->checksum) return -1;
    if (out->version == PD_PATCH_VERSION && n < (int)sizeof *out) return -1;  /* truncated */
    if (patch_migrate(out) != 0) return -1;
    pm_clean_patch(out);
    return 0;
}

static int pm_read_user(int id, PDPatch *out)
{
    uint8_t buf[sizeof(PDPatch)];
    char path[32];
    int n;
    if (id < 1 || !out) return -1;
    pm_path(path, (int)sizeof path, id);
    n = vibe_store_read(path, buf, (int)sizeof buf);
    if (n < 16) return -1;
    return pm_parse_patch(buf, n, out);
}

static void pm_factory_patch(int slot, PDPatch *out)
{
    int i;
    pd_zero(out, (int)sizeof *out);
    out->program = slot;
    out->category = patch_factory_category(slot);
    patch_sanitize_name(out->name, PD_PATCH_NAME_MAX, PD_PROGRAM_NAMES[slot], "Factory Patch");
    for (i = 0; i < 12; i++) out->ctrl[i] = PD_DEFAULTS[slot][i];
    out->master = PM_FACTORY_MASTER;
    out->octave = 0.0f;
    for (i = 0; i < PD_PATCH_SLOTS; i++) out->slots[i].gain = 1.0f;
    patch_seal(out);
}

/* ---- index --------------------------------------------------------------- */

int patch_factory_count(void) { return (int)PD_PRESET_COUNT; }
int patch_user_count(void) { return g_userCount; }
int patch_count(void) { return (int)PD_PRESET_COUNT + g_userCount; }
int patch_is_user(int index) { return index >= (int)PD_PRESET_COUNT && index < patch_count(); }

int patch_program_of(int index)
{
    if (index < 0 || index >= patch_count()) return -1;
    if (index < (int)PD_PRESET_COUNT) return index;
    return (int)g_userProgs[index - (int)PD_PRESET_COUNT];
}

int patch_factory_category(int program)
{
    if (program < 0 || program >= PD_PRESET_COUNT) return PD_CAT_DRUMS;
    if (program >= PD_STEEL_DRUM && program <= PD_XYLOPHONE) return PD_CAT_KEYS;
    if (program <= PD_BRUSH_KIT) return PD_CAT_DRUMS;
    return PD_CAT_PERCUSSION;   /* Latin, Wood, Metal, Salsa, Orchestral, Folk */
}

const char *patch_category_name(int category)
{
    switch (category)
    {
    case PD_CAT_DRUMS:      return "Drum Kits";
    case PD_CAT_PERCUSSION: return "Percussion";
    case PD_CAT_KEYS:       return "Keys";
    default:                return "";
    }
}

int patch_category_of(int index)
{
    if (index < 0 || index >= patch_count()) return -1;
    if (index < (int)PD_PRESET_COUNT) return patch_factory_category(index);
    return (int)g_userCats[index - (int)PD_PRESET_COUNT];
}

int patch_category_count(int category)
{
    int i, n = 0;
    if (category < 0 || category >= PD_CAT_COUNT) return 0;
    for (i = 0; i < patch_count(); i++)
        if (patch_category_of(i) == category) n++;
    return n;
}

int patch_index_in_category(int category, int nth)
{
    int i, n = 0;
    if (category < 0 || category >= PD_CAT_COUNT || nth < 0) return -1;
    for (i = 0; i < patch_count(); i++)
    {
        if (patch_category_of(i) != category) continue;
        if (n == nth) return i;
        n++;
    }
    return -1;
}

int patch_user_id_of(int index)
{
    if (!patch_is_user(index)) return -1;
    return g_userIds[index - (int)PD_PRESET_COUNT];
}

int patch_index_of_user_id(int id)
{
    int i;
    for (i = 0; i < g_userCount; i++)
        if (g_userIds[i] == id) return (int)PD_PRESET_COUNT + i;
    return -1;
}

const char *patch_name_of(int index)
{
    if (index < 0 || index >= patch_count()) return "";
    if (index < (int)PD_PRESET_COUNT) return PD_PROGRAM_NAMES[index];
    return g_userNames[index - (int)PD_PRESET_COUNT];
}

int patch_read(int index, PDPatch *out)
{
    if (!out || index < 0 || index >= patch_count()) return -1;
    if (index < (int)PD_PRESET_COUNT)
    {
        pm_factory_patch(index, out);
        return 0;
    }
    return pm_read_user(g_userIds[index - (int)PD_PRESET_COUNT], out);
}

int patch_current_index(void) { return g_current; }

/* ---- scanning ------------------------------------------------------------- */

void patch_manager_init(void)
{
    static char listbuf[4096];
    static int raw[PD_MAX_USER_PATCHES * 2];
    int rawCount = 0, n, i, pos;

    g_userCount = 0;
    g_current = -1;
    g_uuidCounter = 1;
    pd_zero(g_present, (int)sizeof g_present);

    n = vibe_store_list(listbuf, (int)sizeof listbuf - 1);
    if (n > 0)
    {
        pos = 0;
        if (n >= (int)sizeof listbuf - 1) n = (int)sizeof listbuf - 2;
        listbuf[n] = 0;
        while (pos < n)
        {
            int end = pos, id = 0, digits = 0, ok;
            while (end < n && listbuf[end] != '\n') end++;
            /* line is listbuf[pos..end) (may end in '\r') */
            {
                int L = end - pos;
                while (L > 0 && listbuf[pos + L - 1] == '\r') L--;
                listbuf[pos + L] = 0;
                if (pm_starts(listbuf + pos, "patches/user_") && pm_ends(listbuf + pos, ".pd"))
                {
                    const char *d = listbuf + pos + 13;
                    const char *e = d;
                    ok = 1;
                    while (*e && *e != '.')
                    {
                        if (*e < '0' || *e > '9') { ok = 0; break; }
                        id = id * 10 + (*e - '0');
                        digits++;
                        e++;
                    }
                    if (ok && digits > 0 && *e == '.' && id >= 1 && id <= PM_ID_MAX)
                    {
                        pm_set_present(id, 1);
                        if (rawCount < (int)(sizeof raw / sizeof raw[0])) raw[rawCount++] = id;
                    }
                }
            }
            pos = end + 1;
        }
    }

    /* sort the raw ids (insertion sort; the list is small) */
    for (i = 1; i < rawCount; i++)
    {
        int v = raw[i], j = i - 1;
        while (j >= 0 && raw[j] > v) { raw[j + 1] = raw[j]; j--; }
        raw[j + 1] = v;
    }

    for (i = 0; i < rawCount && g_userCount < PD_MAX_USER_PATCHES; i++)
    {
        PDPatch tmp;
        if (pm_read_user(raw[i], &tmp) != 0) continue;   /* corrupt: invisible, id stays present */
        g_userIds[g_userCount] = raw[i];
        g_userProgs[g_userCount] = tmp.program;
        g_userCats[g_userCount] = tmp.category;
        patch_sanitize_name(g_userNames[g_userCount], PD_PATCH_NAME_MAX, tmp.name, "User Patch");
        g_userCount++;
        if ((uint32_t)raw[i] + 1 > g_uuidCounter) g_uuidCounter = (uint32_t)raw[i] + 1;
    }
}

/* ---- writing / creating ----------------------------------------------------- */

int patch_write(int index, PDPatch *p)
{
    char path[32];
    int ui;
    if (!p || !patch_is_user(index)) return -1;
    ui = index - (int)PD_PRESET_COUNT;
    pm_clean_patch(p);
    if (pm_uuid_empty(p)) pm_make_uuid(p, g_userIds[ui]);
    patch_seal(p);
    pm_path(path, (int)sizeof path, g_userIds[ui]);
    if (vibe_store_write(path, p, (int)sizeof *p) != 0) return -1;
    g_userProgs[ui] = p->program;
    g_userCats[ui] = p->category;
    patch_sanitize_name(g_userNames[ui], PD_PATCH_NAME_MAX, p->name, "User Patch");
    pm_copy(p->name, PD_PATCH_NAME_MAX, g_userNames[ui]);
    return 0;
}

static int pm_create_internal(PDPatch *p, int keep_uuid)
{
    char path[32];
    int id, ui, at;
    if (!p || g_userCount >= PD_MAX_USER_PATCHES) return -1;
    id = 1;
    while (id <= PM_ID_MAX && pm_present(id)) id++;
    if (id > PM_ID_MAX) return -1;

    pm_clean_patch(p);
    /* a fresh slot gets a fresh uuid (overwrite keeps its uuid in
       patch_write; a file import may keep the uuid it carries) */
    if (!keep_uuid || pm_uuid_empty(p)) pm_make_uuid(p, id);
    patch_seal(p);
    pm_path(path, (int)sizeof path, id);
    if (vibe_store_write(path, p, (int)sizeof *p) != 0) return -1;
    pm_set_present(id, 1);

    at = g_userCount;
    while (at > 0 && g_userIds[at - 1] > id) at--;
    for (ui = g_userCount; ui > at; ui--)
    {
        g_userIds[ui] = g_userIds[ui - 1];
        g_userProgs[ui] = g_userProgs[ui - 1];
        g_userCats[ui] = g_userCats[ui - 1];
        pm_copy(g_userNames[ui], PD_PATCH_NAME_MAX, g_userNames[ui - 1]);
    }
    g_userIds[at] = id;
    g_userProgs[at] = p->program;
    g_userCats[at] = p->category;
    patch_sanitize_name(g_userNames[at], PD_PATCH_NAME_MAX, p->name, "User Patch");
    g_userCount++;
    return (int)PD_PRESET_COUNT + at;
}

int patch_create(PDPatch *p)
{
    return pm_create_internal(p, 0);
}

/* Import a patch file's bytes (media file, Editor upload): parse and
 * migrate like a store read, then add it as a new user patch keeping
 * its name/category/uuid. A name that is already taken gets the
 * usual "<name> Copy[, N]" treatment. Returns the new unified index
 * or -1 (bad size, corrupt, too new, library full). */
int patch_import_bytes(const uint8_t *data, int len)
{
    PDPatch p;
    char base[PD_PATCH_NAME_MAX];
    if (!data || len < 16 || len > (int)sizeof(PDPatch)) return -1;
    if (pm_parse_patch(data, len, &p) != 0) return -1;
    pm_copy(base, (int)sizeof base, p.name);
    if (pm_name_taken(base))
    {
        char uniq[PD_PATCH_NAME_MAX];
        patch_unique_copy_name(base, uniq, (int)sizeof uniq);
        pd_zero(p.name, PD_PATCH_NAME_MAX);
        pm_copy(p.name, PD_PATCH_NAME_MAX, uniq);
    }
    return pm_create_internal(&p, 1);
}

int patch_rename(int index, const char *name)
{
    PDPatch p;
    char clean[PD_PATCH_NAME_MAX];
    if (!patch_is_user(index)) return -1;
    if (patch_read(index, &p) != 0) return -1;
    patch_sanitize_name(clean, sizeof clean, name, g_userNames[index - (int)PD_PRESET_COUNT]);
    pd_zero(p.name, PD_PATCH_NAME_MAX);
    pm_copy(p.name, PD_PATCH_NAME_MAX, clean);
    return patch_write(index, &p);
}

int patch_set_category(int index, int category)
{
    PDPatch p;
    if (!patch_is_user(index) || category < 0 || category >= PD_CAT_COUNT) return -1;
    if (patch_read(index, &p) != 0) return -1;
    p.category = category;
    return patch_write(index, &p);
}

int patch_duplicate(int index, const PDPatch *src)
{
    PDPatch tmp;
    char name[PD_PATCH_NAME_MAX];
    if (index < 0 || index >= patch_count()) return -1;
    if (src) tmp = *src;
    else if (patch_read(index, &tmp) != 0) return -1;
    patch_unique_copy_name(tmp.name, name, PD_PATCH_NAME_MAX);
    pd_zero(tmp.name, PD_PATCH_NAME_MAX);
    pm_copy(tmp.name, PD_PATCH_NAME_MAX, name);
    tmp.checksum = 0;
    pd_zero(tmp.uuid, 16);                 /* create() stamps a fresh one */
    return patch_create(&tmp);
}

int patch_delete_patch(int index)
{
    char path[32];
    int ui, i;
    if (!patch_is_user(index)) return -1;
    ui = index - (int)PD_PRESET_COUNT;
    pm_path(path, (int)sizeof path, g_userIds[ui]);
    if (vibe_store_delete(path) != 0) return -1;
    pm_set_present(g_userIds[ui], 0);
    for (i = ui; i + 1 < g_userCount; i++)
    {
        g_userIds[i] = g_userIds[i + 1];
        g_userProgs[i] = g_userProgs[i + 1];
        g_userCats[i] = g_userCats[i + 1];
        pm_copy(g_userNames[i], PD_PATCH_NAME_MAX, g_userNames[i + 1]);
    }
    g_userCount--;
    if (g_current == index) g_current = -1;
    else if (g_current > index) g_current--;
    return 0;
}

/* ---- current-patch reference ---------------------------------------------- */

static void pm_format_ref(int index, char *buf, int max)
{
    int n = 0;
    buf[0] = 0;
    if (index < 0) return;
    if (index < (int)PD_PRESET_COUNT)
    {
        pm_append(buf, max, &n, "factory:");
        pm_append(buf, max, &n, PM_FACTORY_SLUGS[index]);
    }
    else if (patch_is_user(index))
    {
        char path[32];
        int plen, i;
        pm_path(path, (int)sizeof path, g_userIds[index - (int)PD_PRESET_COUNT]);
        plen = pm_len(path);
        if (plen > 3 && pm_ends(path, ".pd")) plen -= 3;   /* ref uses the file stem */
        pm_append(buf, max, &n, "user:");
        for (i = 8; i < plen && n < max - 1; i++) buf[n++] = path[i];   /* skip "patches/" */
        buf[n] = 0;
    }
}

int patch_set_current(int index)
{
    char ref[48];
    if (index < 0 || index >= patch_count()) return -1;
    g_current = index;
    pm_format_ref(index, ref, (int)sizeof ref);
    vibe_store_write("meta/current_patch.txt", ref, pm_len(ref));
    return 0;
}

int patch_last_index(void)
{
    char buf[64];
    int n, i;
    pd_zero(buf, (int)sizeof buf);
    n = vibe_store_read("meta/current_patch.txt", buf, (int)sizeof buf - 1);
    if (n <= 0) return -1;
    if (n >= (int)sizeof buf - 1) n = (int)sizeof buf - 2;
    buf[n] = 0;

    if (pm_starts(buf, "factory:"))
    {
        const char *rest = buf + 8;
        int allDigits = rest[0] != 0, v = 0;
        for (i = 0; rest[i]; i++)
        {
            if (rest[i] < '0' || rest[i] > '9') { allDigits = 0; break; }
            v = v * 10 + (rest[i] - '0');
        }
        if (allDigits) return (v >= 0 && v < (int)PD_PRESET_COUNT) ? v : -1;
        for (i = 0; i < (int)PD_PRESET_COUNT; i++)
        {
            int j, eq = 1;
            if (pm_len(PM_FACTORY_SLUGS[i]) != pm_len(rest)) continue;
            for (j = 0; rest[j]; j++) if (PM_FACTORY_SLUGS[i][j] != rest[j]) { eq = 0; break; }
            if (eq) return i;
        }
        return -1;
    }
    if (pm_starts(buf, "user"))
    {
        /* "user:user_014", "user:014", "user_014" - take the trailing number */
        int id = 0, place = 1, any = 0;
        const char *t = buf + pm_len(buf);   /* one past the last character */
        while (t > buf && (t[-1] == ' ' || t[-1] == '\r' || t[-1] == '\n')) t--;
        while (t > buf && t[-1] >= '0' && t[-1] <= '9')
        {
            id += (t[-1] - '0') * place;
            place *= 10;
            any = 1;
            t--;
        }
        return any ? patch_index_of_user_id(id) : -1;
    }
    return -1;
}
