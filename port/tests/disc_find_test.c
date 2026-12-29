/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host test of the disc finder (vita/src/disc/mp5_dfind.c): small synthetic discs (disc_fmt_gen.py, find_tree/) laid out like the Vita's folders; each case says which file
 * must be chosen, or which problem must be reported.  usage: disc_find_test <find_tree dir> */
#define _GNU_SOURCE
#include "../vita/src/disc/mp5_dfind.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef DFT_BINARY
#define DFT_BINARY 0
#endif
static char g_root[400];
static int g_fail;
#define CHECK(c, ...) do { if (!(c)) { printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); ++g_fail; } } while (0)

/* "ux0:data/mp4" -> <root>/ux0/data/mp4 ; a path that is already absolute stays */
static void map_path(const char* p, char* out, size_t cap)
{
    if (p[0] == '/') { snprintf(out, cap, "%s", p); return; }
    snprintf(out, cap, "%s/", g_root);
    { size_t n = strlen(out); size_t i; for (i = 0; p[i] && n + 1 < cap; ++i) out[n++] = p[i] == ':' ? '/' : p[i]; out[n] = 0; }
}

static int p_list(void* ctx, const char* dir, Mp5DFindEmit emit, void* ec)
{
    char m[500]; DIR* d; struct dirent* e;
    (void) ctx;
    map_path(dir, m, sizeof m);
    d = opendir(m);
    if (!d) return -1;
    while ((e = readdir(d))) {
        struct stat st; char f[700];
        snprintf(f, sizeof f, "%s/%s", m, e->d_name);
        if (stat(f, &st) == 0) emit(ec, e->d_name, S_ISDIR(st.st_mode), (uint64_t) st.st_size);
    }
    closedir(d);
    return 0;
}
typedef struct { int fd; } PF;
static int p_read(void* ctx, void* out, size_t n, uint64_t off)
{
    unsigned char* o = (unsigned char*) out; int fd = ((PF*) ctx)->fd;
    while (n) { ssize_t r = pread(fd, o, n, (off_t) off); if (r < 0) return MP5_DIMG_IOERR; if (r == 0) return MP5_DIMG_EOF; o += r; off += (uint64_t) r; n -= (size_t) r; }
    return 0;
}
static int p_open(void* ctx, const char* path, Mp5DImgIO* io, uint64_t* size, void** h)
{
    char m[500]; struct stat st; PF* f;
    (void) ctx;
    map_path(path, m, sizeof m);
    f = (PF*) malloc(sizeof *f);
    f->fd = open(m, O_RDONLY | DFT_BINARY);
    if (f->fd < 0 || fstat(f->fd, &st)) { free(f); return -1; }
    io->ctx = f; io->read = p_read; *size = (uint64_t) st.st_size; *h = f;
    return 0;
}
static void p_close(void* ctx, void* h) { (void) ctx; if (h) { close(((PF*) h)->fd); free(h); } }

static void run(const char* name, const char* dir, Mp5DFindResult want, const char* want_file, Mp5DImgFormat want_fmt, const char* want_id)
{
    const Mp5DFindOps ops = { NULL, p_list, p_open, p_close };
    const char* dirs[1]; unsigned char deep[1] = { 1 }; Mp5DFound f;
    dirs[0] = dir;
    mp5_dfind(&ops, NULL, dirs, deep, 1, &f);
    printf("%-14s -> res %d, %s, %s [%s] \"%s\"\n", name, (int) f.res, f.path[0] ? strrchr(f.path, '/') + 1 : "-", mp5_dimg_format_name(f.fmt), f.game_id, f.detail);
    CHECK(f.res == want, "%s: result %d, wanted %d", name, (int) f.res, (int) want);
    if (want_file) CHECK(strstr(f.path, want_file) != NULL, "%s: chose %s, wanted %s", name, f.path, want_file);
    if (want == MP5_FIND_OK) CHECK(f.fmt == want_fmt, "%s: format %s, wanted %s", name, mp5_dimg_format_name(f.fmt), mp5_dimg_format_name(want_fmt));
    if (want_id) CHECK(!strcmp(f.game_id, want_id), "%s: game ID %s, wanted %s", name, f.game_id, want_id);
}

int main(int argc, char** argv)
{
    const Mp5DFindOps ops = { NULL, p_list, p_open, p_close };
    static const char* const k_dirs[] = { "ux0:data/mp4", "ux0:data", "ux0:download", "uma0:data/mp4", "imc0:data/mp4" };
    static const unsigned char k_deep[] = { 1, 0, 1, 1, 1 };
    Mp5DFound f; char buf[500];
    if (argc < 2) { fprintf(stderr, "usage: %s <find_tree>\n", argv[0]); return 2; }
    snprintf(g_root, sizeof g_root, "%s", argv[1]);
    CHECK(mp5_dfind_has_disc_ext("a.ISO") && mp5_dfind_has_disc_ext("x.nkit.iso") && mp5_dfind_has_disc_ext("x.Rvz") && mp5_dfind_has_disc_ext("y.GCM") && mp5_dfind_has_disc_ext("z.ciso") &&
          mp5_dfind_has_disc_ext("z.wia") && mp5_dfind_has_disc_ext("z.gcz") && !mp5_dfind_has_disc_ext("z.txt") && !mp5_dfind_has_disc_ext("iso"), "extension list");
    /* the console's default places, on a tree with a good dump with an odd name, a wrong-region file, a PSP-like .iso, a cut copy and a second good copy further down the list */
    mp5_dfind(&ops, NULL, k_dirs, k_deep, 5, &f);
    printf("default places -> res %d %s [%s] files looked at %u\n", (int) f.res, f.path, f.game_id, f.files_seen);
    CHECK(f.res == MP5_FIND_OK && strstr(f.path, "ux0:data/mp4/Mario Party 4 (USA).iso"), "the dump in the first place wins, whatever its name");
    /* the first place wins even when a later one is plainer */
    snprintf(buf, sizeof buf, "%s/ux0/data/mp4/Mario Party 4 (USA).iso", g_root);
    {   /* explicit path first */
        mp5_dfind(&ops, "ux0:download/mp4 copy.nkit.iso", k_dirs, k_deep, 5, &f);
        CHECK(f.res == MP5_FIND_OK && f.fmt == MP5_DIMG_NKIT && strstr(f.path, "mp4 copy.nkit.iso"), "an explicit path (config.txt disc_iso=) is tried first: %s %s", f.path, mp5_dimg_format_name(f.fmt));
    }
    { const char* d2[] = { "ux0:download", "uma0:data/mp4" }; unsigned char dp[] = { 1, 1 };
      mp5_dfind(&ops, NULL, d2, dp, 2, &f);
      CHECK(f.res == MP5_FIND_OK && strstr(f.path, "mp4 copy.nkit.iso"), "download folder: a cut copy and a GALE01 are passed over, the NKit copy is found: %s", f.path); }
    run("good only", "s_good_only", MP5_FIND_OK, "a.iso", MP5_DIMG_ISO, "GMPE01");
    run("pal only", "s_pal_only", MP5_FIND_WRONG_GAME, NULL, 0, "GP5P01");
    run("gale only", "s_gale_only", MP5_FIND_WRONG_GAME, NULL, 0, "GALE01");
    run("cut only", "s_cut_only", MP5_FIND_TRUNCATED, "x.iso", 0, NULL);
    run("cut + pal", "s_cut_and_pal", MP5_FIND_TRUNCATED, "cut.iso", 0, NULL);
    run("not a disc", "s_notdisc", MP5_FIND_NOT_DISC, NULL, 0, NULL);
    run("wii iso", "s_wii", MP5_FIND_UNSUPPORTED, NULL, 0, NULL);
    run("psp ciso", "s_psp_ciso", MP5_FIND_UNSUPPORTED, NULL, 0, NULL);
    run("subfolder", "s_sub", MP5_FIND_OK, "deep.iso", MP5_DIMG_ISO, "GMPE01");
    run("four formats", "s_two_formats", MP5_FIND_OK, "a.iso", MP5_DIMG_ISO, "GMPE01");
    run("rvz upper-case", "s_rvz_only", MP5_FIND_OK, "Mario Party 4.RVZ", MP5_DIMG_RVZ, "GMPE01");
    run("cut rvz", "s_cut_rvz", MP5_FIND_TRUNCATED, "cut.rvz", 0, NULL);
    run("empty folder", "empty", MP5_FIND_NONE, NULL, 0, NULL);
    run("no folder", "does_not_exist", MP5_FIND_NONE, NULL, 0, NULL);
    printf("%s\n", g_fail ? "SOME TESTS FAILED" : "ALL PASSED");
    return g_fail ? 1 : 0;
}
