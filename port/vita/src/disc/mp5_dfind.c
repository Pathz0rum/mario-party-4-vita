/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "mp5_dfind.h"
#include "../vita_fst_check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ieq(char a, char b) { if (a >= 'A' && a <= 'Z') a = (char) (a + 32); if (b >= 'A' && b <= 'Z') b = (char) (b + 32); return a == b; }
static int has_suffix(const char* s, const char* suf)
{
    const size_t n = strlen(s), m = strlen(suf);
    size_t i;
    if (n < m) return 0;
    for (i = 0; i < m; ++i) if (!ieq(s[n - m + i], suf[i])) return 0;
    return 1;
}
int mp5_dfind_has_disc_ext(const char* name)
{
    static const char* const k_ext[] = { ".iso", ".gcm", ".rvz", ".wia", ".ciso", ".gcz", ".nkit" };
    unsigned i;
    for (i = 0; i < sizeof k_ext / sizeof k_ext[0]; ++i) if (has_suffix(name, k_ext[i])) return 1;
    return 0;
}

static void clean_id(char* dst, const unsigned char* h)
{
    int i;
    for (i = 0; i < 6; ++i) dst[i] = (h[i] >= 32 && h[i] < 127) ? (char) h[i] : '?';
    dst[6] = 0;
}

static const char* base_name(const char* p) { const char* s = strrchr(p, '/'); const char* c = strrchr(p, ':'); if (c && (!s || c > s)) s = c; return s ? s + 1 : p; }

void mp5_dfind_judge(const Mp5DFindOps* ops, const char* path, Mp5DFound* out)
{
    Mp5DImgIO io;
    uint64_t size = 0;
    void* h = NULL;
    Mp5DImg* img = NULL;
    unsigned char hdr[0x440], *fst = NULL;
    char why[160];
    Mp5DImgOpen r;
    memset(out, 0, sizeof *out);
    snprintf(out->path, sizeof out->path, "%s", path);
    if (strlen(path) >= sizeof out->path) { out->res = MP5_FIND_DAMAGED; snprintf(out->detail, sizeof out->detail, "%s: the folder path is too long, move the file to ux0:data/mp4/", base_name(path)); return; }
    if (ops->open(ops->ctx, path, &io, &size, &h) < 0) { out->res = MP5_FIND_DAMAGED; snprintf(out->detail, sizeof out->detail, "%s cannot be opened", base_name(path)); return; }
    out->file_size = size;
    r = mp5_dimg_open(&img, &io, size, 1u << 20, NULL, why, sizeof why);
    if (r != MP5_DIMG_OK) {
        out->res = r == MP5_DIMG_E_NOT_DISC ? MP5_FIND_NOT_DISC : r == MP5_DIMG_E_TRUNCATED ? MP5_FIND_TRUNCATED : r == MP5_DIMG_E_UNSUPPORTED ? MP5_FIND_UNSUPPORTED : MP5_FIND_DAMAGED;
        snprintf(out->detail, sizeof out->detail, "%s: %s", base_name(path), why[0] ? why : "cannot be read");
        goto done;
    }
    out->fmt = mp5_dimg_format(img);
    out->disc_size = mp5_dimg_disc_size(img);
    if (mp5_dimg_read(img, hdr, sizeof hdr, 0) < 0 || hdr[0x1C] != 0xC2 || hdr[0x1D] != 0x33 || hdr[0x1E] != 0x9F || hdr[0x1F] != 0x3D) {
        out->res = MP5_FIND_DAMAGED; snprintf(out->detail, sizeof out->detail, "%s: the disc header cannot be read", base_name(path)); goto done;
    }
    clean_id(out->game_id, hdr);
    if (!mp5_dfind_id_ok((const char*) hdr)) {
        out->res = MP5_FIND_WRONG_GAME;
        snprintf(out->detail, sizeof out->detail, "%s is %s", base_name(path), out->game_id);
        goto done;
    }
    {
        const uint32_t fst_off = mp5_fst_be32(hdr + 0x424), fst_size = mp5_fst_be32(hdr + 0x428);
        uint32_t n, i;
        char fw[120];
        if (fst_size < 12u || fst_size > MP5_FST_MAX_BYTES || !fst_off) { out->res = MP5_FIND_DAMAGED; snprintf(out->detail, sizeof out->detail, "%s: the disc's file table is not valid", base_name(path)); goto done; }
        if ((uint64_t) fst_off + fst_size > out->disc_size) {
            out->res = MP5_FIND_TRUNCATED; snprintf(out->detail, sizeof out->detail, "%s stops at %llu MB: the file table is missing", base_name(path), (unsigned long long) (size >> 20)); goto done;
        }
        fst = (unsigned char*) malloc(fst_size);
        if (!fst) { out->res = MP5_FIND_DAMAGED; snprintf(out->detail, sizeof out->detail, "out of memory"); goto done; }
        if (mp5_dimg_read(img, fst, fst_size, fst_off) < 0) { out->res = MP5_FIND_DAMAGED; snprintf(out->detail, sizeof out->detail, "%s: the file table cannot be read (damaged file or card)", base_name(path)); goto done; }
        if (mp5_fst_validate(fst, fst_size, 0, fw, sizeof fw) < 0) { out->res = MP5_FIND_DAMAGED; snprintf(out->detail, sizeof out->detail, "%s: %s", base_name(path), fw); goto done; }
        n = mp5_fst_be32(fst + 8);
        for (i = 1; i < n; ++i) {       /* the last file must end inside the image */
            const unsigned char* e = fst + 12u * i;
            if (!e[0] && (uint64_t) mp5_fst_be32(e + 4) + mp5_fst_be32(e + 8) > out->disc_size) {
                out->res = MP5_FIND_TRUNCATED;
                snprintf(out->detail, sizeof out->detail, "%s is incomplete (a file ends past its end)", base_name(path));
                goto done;
            }
        }
        out->res = MP5_FIND_OK;
        snprintf(out->detail, sizeof out->detail, "%s", base_name(path));
    }
done:
    free(fst);
    mp5_dimg_close(img);
    ops->close(ops->ctx, h);
}

/* ---- scanning ------------------------------------------------------------------------------------------------------------------------ */
typedef struct { char name[256]; uint64_t size; int is_dir; } Ent;      /* (a Vita file name is at most 255 bytes) */
#define MAX_ENTS 4096u      /* a folder holds a handful of disc files; only those and the sub-folders are kept, and never more than this */
typedef struct { Ent* e; unsigned n, cap; } EntList;
static void collect(void* ec, const char* name, int is_dir, uint64_t size)
{
    EntList* l = (EntList*) ec;
    if (name[0] == '.' ) return;
    if (!is_dir && (size == 0 || !mp5_dfind_has_disc_ext(name))) return;   /* (an empty file is no copy at all; a short one is a cut copy and says so) */
    if (l->n >= MAX_ENTS) return;
    if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 32; Ent* ne = (Ent*) realloc(l->e, l->cap * sizeof(Ent)); if (!ne) { l->cap = l->n; return; } l->e = ne; }
    snprintf(l->e[l->n].name, sizeof l->e[l->n].name, "%s", name);
    l->e[l->n].size = size; l->e[l->n].is_dir = is_dir; ++l->n;
}
static int cmp_ent(const void* a, const void* b) { return strcmp(((const Ent*) a)->name, ((const Ent*) b)->name); }

static int fmt_rank(Mp5DImgFormat f)
{
    switch (f) { case MP5_DIMG_ISO: return 0; case MP5_DIMG_NKIT: return 1; case MP5_DIMG_CISO: return 2; case MP5_DIMG_RVZ: return 3; case MP5_DIMG_GCZ: return 4; case MP5_DIMG_WIA: return 5; default: return 9; }
}
static int fail_rank(Mp5DFindResult r)       /* which problem is the most useful to show when nothing is usable */
{
    switch (r) { case MP5_FIND_TRUNCATED: return 5; case MP5_FIND_WRONG_GAME: return 4; case MP5_FIND_UNSUPPORTED: return 3; case MP5_FIND_DAMAGED: return 2; case MP5_FIND_NOT_DISC: return 1; default: return 0; }
}

typedef struct { Mp5DFound best; int have_best; Mp5DFound worst; int have_fail; unsigned seen; } Scan;

static void consider(const Mp5DFindOps* ops, const char* path, Scan* s)
{
    Mp5DFound f;
    ++s->seen;
    mp5_dfind_judge(ops, path, &f);
    if (f.res == MP5_FIND_OK) {
        if (!s->have_best || fmt_rank(f.fmt) < fmt_rank(s->best.fmt)) { s->best = f; s->have_best = 1; }
    } else if (!s->have_fail || fail_rank(f.res) > fail_rank(s->worst.res)) { s->worst = f; s->have_fail = 1; }
}

static void scan_dir(const Mp5DFindOps* ops, const char* dir, int deep, Scan* s)
{
    EntList l = { 0 };
    char path[560];
    unsigned i;
    if (ops->list(ops->ctx, dir, collect, &l) < 0) { free(l.e); return; }
    if (l.n) qsort(l.e, l.n, sizeof(Ent), cmp_ent);
    for (i = 0; i < l.n; ++i) {
        const size_t dl = strlen(dir);
        const char* sep = (dl && (dir[dl - 1] == '/' || dir[dl - 1] == ':')) ? "" : "/";
        snprintf(path, sizeof path, "%s%s%s", dir, sep, l.e[i].name);
        if (l.e[i].is_dir) { if (deep) scan_dir(ops, path, 0, s); }
        else if (mp5_dfind_has_disc_ext(l.e[i].name) && l.e[i].size > 0) consider(ops, path, s);   /* (an empty file is no copy at all; a short one is a cut copy and says so) */
    }
    free(l.e);
}

void mp5_dfind(const Mp5DFindOps* ops, const char* explicit_path, const char* const* dirs, const unsigned char* deep, unsigned ndirs, Mp5DFound* out)
{
    Scan s;
    unsigned i;
    memset(&s, 0, sizeof s);
    memset(out, 0, sizeof *out);
    if (explicit_path && explicit_path[0]) { consider(ops, explicit_path, &s); }
    for (i = 0; i < ndirs && !s.have_best; ++i) scan_dir(ops, dirs[i], deep ? deep[i] : 0, &s);
    if (s.have_best) { *out = s.best; out->files_seen = s.seen; return; }
    if (s.have_fail) { *out = s.worst; out->files_seen = s.seen; return; }
    out->res = MP5_FIND_NONE;
    out->files_seen = s.seen;
}
