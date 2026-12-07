/*
 * Host test for patch_manager.c / patch_migration.c: the Vibe store is
 * stubbed with an in-memory file map, everything else is the real code.
 *
 *   zig cc tools/patch_manager_test.c \
 *     firmware/physical-drummer/patch_manager.c \
 *     firmware/physical-drummer/patch_migration.c \
 *     -I sdk/sdk/include -I firmware/physical-drummer \
 *     -o build/patch-manager-test.exe
 *   build/patch-manager-test.exe     (exit 0 = all pass)
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "patch_manager.h"
#include "patch_migration.h"

/* ---- stub store ---------------------------------------------------------- */

typedef struct { char name[64]; uint8_t data[4096]; int len; int used; } StubFile;
static StubFile g_files[32];

static StubFile *stub_find(const char *name)
{
    int i;
    for (i = 0; i < 32; i++)
        if (g_files[i].used && !strcmp(g_files[i].name, name)) return &g_files[i];
    return 0;
}

static StubFile *stub_put(const char *name, const void *data, int len)
{
    StubFile *f = stub_find(name);
    int i;
    if (!f) {
        for (i = 0; i < 32; i++) if (!g_files[i].used) { f = &g_files[i]; break; }
    }
    if (!f || len > (int)sizeof f->data) return 0;
    snprintf(f->name, sizeof f->name, "%s", name);
    memcpy(f->data, data, len);
    f->len = len;
    f->used = 1;
    return f;
}

int vibe_store_write(const char *name, const void *data, int bytes)
{
    return stub_put(name, data, bytes) ? 0 : -1;
}

int vibe_store_read(const char *name, void *data, int max_bytes)
{
    StubFile *f = stub_find(name);
    int n;
    if (!f) return -1;
    n = f->len < max_bytes ? f->len : max_bytes;
    memcpy(data, f->data, n);
    return n;
}

int vibe_store_read_at(const char *name, int offset, void *data, int bytes)
{
    StubFile *f = stub_find(name);
    int n;
    if (!f || offset < 0) return -1;
    if (offset >= f->len) return 0;
    n = f->len - offset; if (n > bytes) n = bytes;
    memcpy(data, f->data + offset, n);
    return n;
}

int vibe_store_size(const char *name)
{
    StubFile *f = stub_find(name);
    return f ? f->len : -1;
}

int vibe_store_delete(const char *name)
{
    StubFile *f = stub_find(name);
    if (!f) return -1;
    f->used = 0;
    return 0;
}

int vibe_store_list(char *names, int max_bytes)
{
    int n = 0, i, L;
    for (i = 0; i < 32; i++) {
        if (!g_files[i].used) continue;
        L = (int)strlen(g_files[i].name) + 1;
        if (n + L > max_bytes) break;
        memcpy(names + n, g_files[i].name, L - 1);
        names[n + L - 1] = '\n';
        n += L;
    }
    return n;
}

/* ---- the test -------------------------------------------------------------- */

static int g_failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); g_failures++; } \
    else printf("ok: %s\n", msg); \
} while (0)

static void fill_patch(PDPatch *p, const char *name, int program)
{
    int i;
    memset(p, 0, sizeof *p);
    snprintf(p->name, sizeof p->name, "%s", name);
    p->program = program;
    p->category = PD_CAT_KEYS;   /* deliberately not the base program's category */
    for (i = 0; i < 12; i++) p->ctrl[i] = 0.1f * (float)i;
    p->ctrl[10] = 2.0f;
    p->ctrl[11] = -3.0f;
    p->master = 0.8f;
    p->octave = 1.0f;
    p->slots[0].kind = 16;
    p->slots[0].freq = 55.0f; p->slots[0].p1 = 1.5f; p->slots[0].p2 = 2.5f;
    p->slots[0].pan = -0.25f; p->slots[0].gain = 1.2f;
    p->geo[0].width = 42.0f; p->geo[0].height = 30.0f; p->geo[0].tension = 0.7f;
    p->slots[1].kind = 17;
    p->cym[1].profile = 3; p->cym[1].diameter = 50.0f;
    snprintf(p->padNames[0], sizeof p->padNames[0], "My Tom");
    p->ens[0] = 0.7f;
    p->ens[1] = 0.25f;
}

/* a patch round-tripped through the files must keep what matters */
static int same_sound(const PDPatch *a, const PDPatch *b)
{
    int i;
    if (a->program != b->program || a->category != b->category || a->master != b->master || a->octave != b->octave) return 0;
    for (i = 0; i < 12; i++) if (a->ctrl[i] != b->ctrl[i]) return 0;
    if (memcmp(a->padNames, b->padNames, sizeof a->padNames) != 0) return 0;
    if (memcmp(a->ens, b->ens, sizeof a->ens) != 0) return 0;
    for (i = 0; i < 16; i++) {
        if (a->slots[i].kind != b->slots[i].kind || a->slots[i].freq != b->slots[i].freq ||
            a->slots[i].p1 != b->slots[i].p1 || a->slots[i].p2 != b->slots[i].p2 ||
            a->slots[i].pan != b->slots[i].pan || a->slots[i].gain != b->slots[i].gain) return 0;
        if (a->geo[i].width != b->geo[i].width || a->geo[i].tension != b->geo[i].tension) return 0;
        if (a->cym[i].diameter != b->cym[i].diameter || a->cym[i].profile != b->cym[i].profile) return 0;
    }
    return 1;
}

int main(void)
{
    PDPatch p, q;
    int idx, idx2, idx3;

    patch_manager_init();
    CHECK(patch_factory_count() == 17, "17 factory patches");
    CHECK(patch_user_count() == 0 && patch_count() == 17, "empty library");
    CHECK(patch_current_index() == -1 && patch_last_index() == -1, "no current patch yet");

    CHECK(patch_read(0, &q) == 0, "factory rock readable");
    CHECK(!strcmp(q.name, "Rock Kit") && q.program == 0, "factory rock name/program");
    CHECK(q.ctrl[0] > 0.59f && q.ctrl[0] < 0.61f && q.master > 0.89f && q.master < 0.91f, "factory rock defaults");
    CHECK(patch_category_of(0) == PD_CAT_DRUMS && patch_category_of(3) == PD_CAT_PERCUSSION &&
          patch_category_of(8) == PD_CAT_KEYS && patch_category_of(16) == PD_CAT_PERCUSSION, "factory categories by program");
    CHECK(q.category == PD_CAT_DRUMS, "factory rock patch carries Drum Kits category");
    CHECK(patch_category_count(PD_CAT_DRUMS) == 3 && patch_category_count(PD_CAT_PERCUSSION) == 6 &&
          patch_category_count(PD_CAT_KEYS) == 8, "factory category counts 3/6/8");
    CHECK(patch_set_category(0, PD_CAT_KEYS) == -1, "factory patch cannot be re-categorized");
    CHECK(patch_delete_patch(0) == -1 && patch_rename(0, "Nope") == -1, "factory patches are read-only");
    fill_patch(&p, "Nope", 0);
    CHECK(patch_write(0, &p) == -1, "factory patch cannot be overwritten");

    /* create + read back */
    fill_patch(&p, "My Studio Kit", 0);
    idx = patch_create(&p);
    CHECK(idx == 17 && patch_user_count() == 1, "created user patch 1 -> index 17");
    CHECK(patch_user_id_of(idx) == 1, "file id 1");
    CHECK(!strcmp(patch_name_of(idx), "My Studio Kit"), "cached name");
    CHECK(patch_read(idx, &q) == 0 && same_sound(&p, &q), "round-trip keeps the sound");
    CHECK(patch_category_of(idx) == PD_CAT_KEYS, "stored category differs from base program's");
    CHECK(patch_category_count(PD_CAT_KEYS) == 9 && patch_index_in_category(PD_CAT_KEYS, 8) == idx, "user patch listed in its category");
    CHECK(memcmp(p.uuid, q.uuid, 16) == 0 && p.uuid[0] == 'P', "uuid stamped and stable");

    /* current-patch reference */
    CHECK(patch_set_current(idx) == 0 && patch_last_index() == idx, "current user patch persists");
    {
        StubFile *f = stub_find("meta/current_patch.txt");
        CHECK(f && f->len == 13 && !memcmp(f->data, "user:user_001", 13), "ref file is user:user_001");
    }
    CHECK(patch_set_current(0) == 0 && patch_last_index() == 0, "current factory persists (slug)");
    CHECK(patch_set_current(16) == 0 && patch_last_index() == 16, "folk slug round-trips");

    /* rescan finds the file again */
    patch_manager_init();
    CHECK(patch_user_count() == 1 && patch_index_of_user_id(1) == 17, "rescan rebuilds the library");

    /* rename touches only the name */
    CHECK(patch_rename(idx, "Big Rock Kit") == 0, "rename ok");
    CHECK(patch_read(idx, &q) == 0 && !strcmp(q.name, "Big Rock Kit") && same_sound(&p, &q), "rename keeps the sound");

    /* re-categorize a user patch */
    CHECK(patch_set_category(idx, PD_CAT_PERCUSSION) == 0 && patch_category_of(idx) == PD_CAT_PERCUSSION, "set category ok");
    CHECK(patch_read(idx, &q) == 0 && q.category == PD_CAT_PERCUSSION, "category persisted in file");

    /* duplicates: naming sequence from the spec */
    idx2 = patch_duplicate(0, 0);
    CHECK(idx2 >= 0 && !strcmp(patch_name_of(idx2), "Rock Kit Copy"), "duplicate of factory: 'Rock Kit Copy'");
    CHECK(patch_category_of(idx2) == PD_CAT_DRUMS, "copy of a factory patch keeps its category");
    idx3 = patch_duplicate(0, 0);
    CHECK(idx3 >= 0 && !strcmp(patch_name_of(idx3), "Rock Kit Copy 2"), "second duplicate: 'Rock Kit Copy 2'");
    CHECK(patch_user_id_of(idx2) != patch_user_id_of(idx3), "duplicates get distinct files");
    {
        PDPatch a, b;
        patch_read(idx2, &a); patch_read(idx3, &b);
        CHECK(memcmp(a.uuid, b.uuid, 16) != 0, "duplicates get distinct uuids");
    }

    /* duplicate with an explicit (working-state) source */
    fill_patch(&p, "Wild Working Copy", 3);
    {
        int idw = patch_duplicate(idx, &p);
        CHECK(idw >= 0 && !strcmp(patch_name_of(idw), "Wild Working Copy Copy"), "duplicate of working state uses its name");
        CHECK(patch_read(idw, &q) == 0 && q.program == 3 && q.slots[0].freq == 55.0f, "working-state duplicate keeps its values");
        CHECK(patch_category_of(idw) == PD_CAT_KEYS, "working-state duplicate keeps its category");
        patch_delete_patch(idw);
    }

    /* delete + id reuse */
    {
        int usedId = patch_user_id_of(idx3);
        CHECK(patch_delete_patch(idx3) == 0, "delete user patch");
        CHECK(patch_index_of_user_id(usedId) == -1, "deleted id gone");
        fill_patch(&p, "Reuse", 1);
        CHECK(patch_create(&p) >= 0, "create after delete");
        CHECK(patch_index_of_user_id(usedId) >= 0, "lowest free id is reused");
        patch_delete_patch(patch_index_of_user_id(usedId));
    }

    /* overwrite keeps uuid */
    {
        unsigned char uuid_before[16];
        patch_read(idx, &q);
        memcpy(uuid_before, q.uuid, 16);
        q.ctrl[0] = 0.33f;
        CHECK(patch_write(idx, &q) == 0, "overwrite user patch");
        patch_read(idx, &q);
        CHECK(q.ctrl[0] > 0.329f && q.ctrl[0] < 0.331f && !memcmp(uuid_before, q.uuid, 16), "overwrite keeps uuid, takes new values");
    }

    /* corrupt file: rejected by read, skipped by scan, id stays present */
    {
        StubFile *f = stub_find("patches/user_001.pd");
        int before = patch_user_count();
        CHECK(f != 0, "user_001 file exists");
        if (f) f->data[100] ^= 0xFF;
        CHECK(patch_read(idx, &q) == -1, "checksum catches a flipped byte");
        patch_manager_init();
        CHECK(patch_user_count() == before - 1, "corrupt patch skipped on scan");
        fill_patch(&p, "After Corruption", 0);
        idx = patch_create(&p);
        CHECK(idx >= 0 && patch_user_id_of(idx) != 1, "corrupt slot id not reused while file exists");
        if (f) f->data[100] ^= 0xFF;   /* repair: content is readable again after rescan */
        patch_manager_init();
        CHECK(patch_index_of_user_id(1) >= 0, "repaired file scans again");
        idx = patch_index_of_user_id(1);
    }

    /* future version: rejected even with a valid checksum */
    {
        StubFile *f = stub_find("patches/user_001.pd");
        PDPatch craft;
        memcpy(&craft, f->data, sizeof craft);
        craft.version = 99;
        craft.checksum = patch_checksum(&craft);
        stub_put("patches/user_001.pd", &craft, sizeof craft);
        CHECK(patch_read(idx, &q) == -1, "version 99 rejected");
        /* v0 migrates to v1 */
        craft.version = 0;
        stub_put("patches/user_001.pd", &craft, sizeof craft);
        patch_manager_init();
        CHECK(patch_index_of_user_id(1) >= 0, "v0 file migrates in on scan");
        idx = patch_index_of_user_id(1);
        CHECK(patch_read(idx, &q) == 0 && q.version == PD_PATCH_VERSION, "v0 reads back as current version");
    }

    /* a genuine v1-layout file (no category field) migrates to v3 */
    {
        PDPatch src;
        uint8_t v1buf[sizeof(PDPatch)];
        int head = (int)sizeof(PDPatch) - 456;   /* v1 ends at cym[]: no category, padNames, ens or checksum */
        uint32_t ver1 = 1;
        int vidx;
        fill_patch(&src, "VeeOne", PD_STEEL_DRUM);
        src.category = PD_CAT_DRUMS;           /* wrong for steel; migration must fix it */
        patch_seal(&src);
        memcpy(v1buf, &src, head);
        memcpy(v1buf + 4, &ver1, 4);
        memcpy(v1buf + head, &src.category, 4);   /* dummy old-checksum slot */
        stub_put("patches/user_011.pd", v1buf, (int)sizeof(PDPatch) - 452);
        patch_manager_init();
        vidx = patch_index_of_user_id(11);
        CHECK(vidx >= 0, "v1-layout file scans in");
        CHECK(patch_read(vidx, &q) == 0 && q.version == PD_PATCH_VERSION && q.program == PD_STEEL_DRUM &&
              q.category == PD_CAT_KEYS && !strcmp(q.name, "VeeOne"), "v1 migrates: category = base program's");
        patch_delete_patch(vidx);
    }

    /* a genuine v2-layout file (category, no pad names) migrates to v3 */
    {
        PDPatch src;
        static uint8_t v2buf[sizeof(PDPatch)];
        int v2head = (int)sizeof(PDPatch) - 448 - 4;   /* through category, no padNames/ens/checksum */
        uint32_t ver2 = 2;
        int vidx;
        fill_patch(&src, "VeeTwo", 0);
        src.category = PD_CAT_KEYS;            /* stored category must survive migration */
        patch_seal(&src);
        memcpy(v2buf, &src, v2head);
        memcpy(v2buf + 4, &ver2, 4);
        memcpy(v2buf + v2head, &src.checksum, 4);   /* dummy old-checksum slot */
        stub_put("patches/user_012.pd", v2buf, (int)sizeof(PDPatch) - 448);
        patch_manager_init();
        vidx = patch_index_of_user_id(12);
        CHECK(vidx >= 0, "v2-layout file scans in");
        CHECK(patch_read(vidx, &q) == 0 && q.version == PD_PATCH_VERSION && q.category == PD_CAT_KEYS &&
              q.padNames[0][0] == 0 && !strcmp(q.name, "VeeTwo"), "v2 migrates: category kept, pad names empty");
        patch_delete_patch(vidx);
    }

    /* a genuine v3-layout file (pad names, no ensemble) migrates to v4 */
    {
        PDPatch src;
        static uint8_t v3buf[sizeof(PDPatch)];
        int v3head = (int)sizeof(PDPatch) - 64 - 4;   /* through padNames, no ens/checksum */
        uint32_t ver3 = 3;
        int vidx;
        fill_patch(&src, "VeeThree", 0);
        src.category = PD_CAT_KEYS;
        patch_seal(&src);
        memcpy(v3buf, &src, v3head);
        memcpy(v3buf + 4, &ver3, 4);
        memcpy(v3buf + v3head, &src.checksum, 4);   /* dummy old-checksum slot */
        stub_put("patches/user_013.pd", v3buf, (int)sizeof(PDPatch) - 64);
        patch_manager_init();
        vidx = patch_index_of_user_id(13);
        CHECK(vidx >= 0, "v3-layout file scans in");
        CHECK(patch_read(vidx, &q) == 0 && q.version == 4 && q.category == PD_CAT_KEYS &&
              !strcmp(q.padNames[0], "My Tom") && q.ens[0] == 0.0f && !strcmp(q.name, "VeeThree"),
              "v3 migrates: names/category kept, ens zero");
        patch_delete_patch(vidx);
    }

    /* truncated / junk files are skipped, not fatal */
    {
        static const char junk[] = "not a patch at all";
        int before = patch_user_count();
        stub_put("patches/user_009.pd", junk, (int)sizeof junk - 1);
        patch_manager_init();
        CHECK(patch_user_count() == before, "junk .pd file skipped");
    }

    /* file import: bytes of a stored patch import as a new user patch */
    {
        static uint8_t filebuf[sizeof(PDPatch) + 8];
        char fname[40];
        StubFile *sf;
        int impIdx, nidx;
        fill_patch(&p, "Import Me", 5);
        p.category = PD_CAT_PERCUSSION;
        impIdx = patch_create(&p);
        snprintf(fname, sizeof fname, "patches/user_%03d.pd", patch_user_id_of(impIdx));
        sf = stub_find(fname);
        CHECK(impIdx >= 0 && sf != 0, "import source patch created");
        if (sf) {
            memcpy(filebuf, sf->data, sizeof(PDPatch));
            nidx = patch_import_bytes(filebuf, (int)sizeof(PDPatch));
            CHECK(nidx >= 0, "import_bytes accepts a patch file");
            if (nidx >= 0) {
                CHECK(patch_read(nidx, &q) == 0 && !strcmp(q.name, "Import Me Copy") &&
                      q.category == PD_CAT_PERCUSSION && q.program == 5 && !strcmp(q.padNames[0], "My Tom"), "import dedupes name, keeps category/program/pad names");
                CHECK(memcmp(q.uuid, p.uuid, 16) == 0, "import keeps the file's uuid");
                patch_delete_patch(nidx);
            }
            filebuf[100] ^= 0xFF;
            CHECK(patch_import_bytes(filebuf, (int)sizeof(PDPatch)) == -1, "import rejects corrupt bytes (checksum)");
            CHECK(patch_import_bytes(filebuf, (int)sizeof(PDPatch) + 1) == -1, "import rejects oversize");
            CHECK(patch_import_bytes(filebuf, 8) == -1, "import rejects tiny input");
            patch_delete_patch(impIdx);
        }
    }

    /* name sanitising + unique copy naming */
    {
        char buf[48], buf2[48];
        patch_sanitize_name(buf, (int)sizeof buf, "  a|b;c\n", "Fallback");
        CHECK(!strchr(buf, '|') && !strchr(buf, ';'), "separators cannot enter a name");
        patch_sanitize_name(buf, (int)sizeof buf, "", "Fallback");
        CHECK(!strcmp(buf, "Fallback"), "empty name falls back");
        patch_unique_copy_name("Rock Kit", buf, (int)sizeof buf);
        patch_unique_copy_name("A very long patch name that keeps going and going on", buf2, (int)sizeof buf2);
        CHECK(strlen(buf2) < 48 && strstr(buf2, "Copy") != 0, "copy name fits with suffix");
        /* 'Rock Kit Copy 2' was deleted above, so it is the next free name */
        CHECK(!strcmp(buf, "Rock Kit Copy 2"), "next copy number reuses the freed name");
    }

    printf(g_failures ? "\n%d FAILURES\n" : "\nALL PASS\n", g_failures);
    return g_failures ? 1 : 0;
}
