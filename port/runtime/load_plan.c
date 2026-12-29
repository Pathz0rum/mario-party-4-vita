/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See port/include/port/load_plan.h.  The lists follow the reads of real sessions (docs/PERF-LOAD.md, port/tools/load_trace.py). */
#include <stdio.h>
#include <string.h>
#include "port/load_plan.h"
#include "port/test_env.h"
#include "game/object.h"
#include "game/objsub.h"
#include "game/audio.h"
#include "game/data.h"
#include "game/gamework_data.h"
#include "host.h"
#include "hitch.h"

#define MAX_ITEMS 160
#define PAUSE_LOAD 2     /* menus, rules, results: nothing on the screen needs every core */
#define PAUSE_PLAY 50    /* a board or a minigame is being played: 128 KiB every 50 ms is 2.5 MB/s */

#undef DATADIR
#define DATADIR(name, path) path,
static const char *const s_dir[] = {
#include "datadir_table.h"
};
#undef DATADIR
#define DIRS ((int)(sizeof s_dir / sizeof s_dir[0]))

static const s32 s_boardDir[9] = { DATADIR_W01, DATADIR_W02, DATADIR_W03, DATADIR_W04, DATADIR_W05, DATADIR_W06, DATADIR_W10, DATADIR_W20, DATADIR_W21 };
static const s16 s_boardOvl[9] = { DLL_w01Dll, DLL_w02Dll, DLL_w03Dll, DLL_w04Dll, DLL_w05Dll, DLL_w06Dll, DLL_w10Dll, DLL_w20Dll, DLL_w21Dll };
static const s32 s_mot[8] = { DATADIR_MARIOMOT, DATADIR_LUIGIMOT, DATADIR_PEACHMOT, DATADIR_YOSHIMOT, DATADIR_WARIOMOT, DATADIR_DONKEYMOT, DATADIR_DAISYMOT, DATADIR_WALUIGIMOT };
static const s32 s_mdl[8] = { DATADIR_MARIOMDL1, DATADIR_LUIGIMDL1, DATADIR_PEACHMDL1, DATADIR_YOSHIMDL1, DATADIR_WARIOMDL1, DATADIR_DONKEYMDL1, DATADIR_DAISYMDL1, DATADIR_WALUIGIMDL1 };
static const s32 s_mdl0[8] = { DATADIR_MARIOMDL0, DATADIR_LUIGIMDL0, DATADIR_PEACHMDL0, DATADIR_YOSHIMDL0, DATADIR_WARIOMDL0, DATADIR_DONKEYMDL0, DATADIR_DAISYMDL0, DATADIR_WALUIGIMDL0 };
/* minigames that also open another minigame's (or the board's) file; seen in the traces */
static const struct { s16 ovl; s32 dir; } s_extra[] = {
    { DLL_m409Dll, DATADIR_BGUEST }, { DLL_m425Dll, DATADIR_M330 }, { DLL_m433Dll, DATADIR_M425 }, { DLL_m434Dll, DATADIR_M430 }, { DLL_m444dll, DATADIR_BOARD },
    { DLL_m448Dll, DATADIR_M412 }, { DLL_m453Dll, DATADIR_M403 }, { DLL_m457Dll, DATADIR_BKOOPA }, { DLL_m458Dll, DATADIR_BKOOPA }, { DLL_m458Dll, DATADIR_BOARD },
    { DLL_m463Dll, DATADIR_BKOOPA }, { DLL_m463Dll, DATADIR_BOARD },
};

enum { SCENE_BOARD, SCENE_INST, SCENE_RESULT };      /* scene */
/* which packed files a scene opens while it starts, where it does not open (nearly) all of the file: from the "[unp]" lines of traced sessions */
static const struct { s16 scene; s32 dir; s16 first, count; } s_use[] = {
#include "load_use.inc"
    { -1, 0, 0, 0 }
};

static PortLoadItem s_item[MAX_ITEMS];
static int s_n, s_hint = -1, s_mgBefore = -1;
static PortLoadSet s_set;
static PortLoadTake s_take;

static PortLoadItem *item(int kind)
{
    static PortLoadItem spare;
    PortLoadItem *q = s_n < MAX_ITEMS ? &s_item[s_n++] : &spare;
    memset(q, 0, sizeof *q);
    q->kind = kind;
    return q;
}
static void add_path(const char *path)
{
    int i;
    for (i = 0; i < s_n; i++) if (s_item[i].kind == PORT_LOAD_FILE && !strcmp(s_item[i].path, path)) return;
    item(PORT_LOAD_FILE)->path = path;
}
static void add_dir(s32 dataNum)
{
    const int d = (int)((u32)dataNum >> 16);
    if (d < DIRS) add_path(s_dir[d]);
}
/* unpack `count` packed files of a directory from `first` on (0: all behind it); after the files themselves in the list */
static void add_unpack(s32 dataNum, int first, int count)
{
    const int d = (int)((u32)dataNum >> 16);
    PortLoadItem *q;
    int i;
    if (d >= DIRS) return;
    for (i = 0; i < s_n; i++) if (s_item[i].kind == PORT_LOAD_UNPACK && s_item[i].dir == d && s_item[i].off == (unsigned)first) return;
    q = item(PORT_LOAD_UNPACK);
    q->path = s_dir[d]; q->dir = d; q->off = (unsigned)first; q->len = (unsigned)count;
}
static void add_use(int scene)
{
    int i;
    for (i = 0; s_use[i].scene >= 0; i++) if (s_use[i].scene == scene) { add_dir(s_use[i].dir); add_unpack(s_use[i].dir, s_use[i].first, s_use[i].count); }
}
static void add_sound(int grp, int set)
{
    unsigned r[32][2];
    int n = msmPortGroupRanges(grp, set, r, 32), i, k;
    for (i = 0; i < n; i++) {
        for (k = 0; k < s_n; k++) if (s_item[k].kind == PORT_LOAD_SOUND && s_item[k].off == r[i][0]) break;
        if (k == s_n && r[i][1]) { PortLoadItem *q = item(PORT_LOAD_SOUND); q->off = r[i][0]; q->len = r[i][1]; }
    }
}
static void add_ovl_sound(int ovl)
{
    int i;
    for (i = 0; sndGrpTable[i].ovl != DLL_NONE; i++)
        if (sndGrpTable[i].ovl == ovl) { if (sndGrpTable[i].grpSet != MSM_GRPSET_NONE) add_sound(-1, sndGrpTable[i].grpSet); return; }
}
static int chr(int p) { const int c = GWPlayerCfg[p].character; return c >= 0 && c < 8 ? c : -1; }
static void add_chars(const s32 *dir) { int p; for (p = 0; p < 4; p++) if (chr(p) >= 0) add_dir(dir[chr(p)]); }
static void add_voices(void) { int p; for (p = 0; p < 4; p++) if (chr(p) >= 0) add_sound(chr(p) + 10, -1); }
/* the players' models: entry 0, 1 or 2 of the file by level of detail (CharModelCreate) */
static void add_char_models(int unpack, int entry) { int p; for (p = 0; p < 4; p++) if (chr(p) >= 0) { if (unpack) add_unpack(s_mdl[chr(p)], entry, 1); else add_dir(s_mdl[chr(p)]); } }
static int board_of(int ovl) { int i; for (i = 0; i < 9; i++) if (s_boardOvl[i] == ovl) return i; return -1; }
static int mg_of(int ovl) { int i; for (i = 0; i <= 62; i++) if (mgInfoTbl[i].ovl == ovl && mgInfoTbl[i].data_dir) return i; return -1; }

/* what overlay `ovl` reads as it starts.  unpack 0: its files, in the order it reads them; 1: what of them can be unpacked before */
static void add_enter(int ovl, int unpack)
{
    static const struct { s16 ovl; s32 dir[4]; } own[] = {
        { DLL_modeseldll, { DATADIR_MODESEL } }, { DLL_mentDll, { DATADIR_MENT } }, { DLL_mgmodedll, { DATADIR_MGMODE } }, { DLL_option, { DATADIR_OPTION } },
        { DLL_present, { DATADIR_PRESENT } }, { DLL_mpexDll, { DATADIR_MPEX } }, { DLL_ztardll, { DATADIR_ZTAR, DATADIR_INSTFONT, DATADIR_MPEX } },
        { DLL_mstoryDll, { DATADIR_MSTORY } }, { DLL_mstory2Dll, { DATADIR_MSTORY2 } }, { DLL_mstory3Dll, { DATADIR_MSTORY3 } },
        { DLL_mstory4Dll, { DATADIR_MSTORY4 } }, { DLL_staffDll, { DATADIR_STAFF } }, { DLL_selmenuDll, { DATADIR_SELMENU } },
    };
    const int b = board_of(ovl), mg = b < 0 ? mg_of(ovl) : -1;
    int i, k;
    if (ovl < 0) return;
    if (b >= 0) {
        if (!unpack) {
            add_dir(DATADIR_BOARD); add_dir(s_boardDir[b]); add_ovl_sound(ovl); add_dir(DATADIR_BGUEST);
            add_char_models(0, 0); add_dir(DATADIR_BKUJIYA); add_dir(DATADIR_BYOKODORI);
        } else { add_unpack(s_boardDir[b], 0, 0); add_use(SCENE_BOARD); add_char_models(1, 1); }
        return;
    }
    if (mg >= 0) {
        if (!unpack) {
            add_dir((s32)mgInfoTbl[mg].data_dir);
            for (i = 0; i < (int)(sizeof s_extra / sizeof s_extra[0]); i++) if (s_extra[i].ovl == ovl) add_dir(s_extra[i].dir);
            add_ovl_sound(ovl); add_char_models(0, 0);
        } else { add_unpack((s32)mgInfoTbl[mg].data_dir, 0, 0); add_char_models(1, 1); }
        return;
    }
    if (ovl == DLL_instDll) {
        if (!unpack) { add_dir(DATADIR_INST); add_char_models(0, 0); }
        else { add_use(SCENE_INST); add_char_models(1, 1); }
        return;
    }
    if (ovl == DLL_resultDll) {
        if (!unpack) { add_dir(DATADIR_RESULT); add_ovl_sound(ovl); }
        else add_use(SCENE_RESULT);
        return;
    }
    for (i = 0; i < (int)(sizeof own / sizeof own[0]); i++) if (own[i].ovl == ovl)
        for (k = 0; k < 4 && own[i].dir[k]; k++) { if (!unpack) add_dir(own[i].dir[k]); else if (k == 0) add_unpack(own[i].dir[k], 0, 0); }
    if (!unpack) {
        add_ovl_sound(ovl);
        if (ovl == DLL_mstoryDll || ovl == DLL_mstory2Dll) for (k = 0; k < 4; k++) if (!GWPlayerCfg[k].iscom && chr(k) >= 0) add_dir(s_mdl0[chr(k)]);      /* the player's own, in full detail */
    }
}
/* the overlay that comes back `level` steps up the call list */
static int back(int level)
{
    const omOvlHisData *h;
    if (omovlhisidx - level < 0) return -1;
    h = omOvlHisGet(level);
    return h ? h->overlay : -1;
}

static int build(int ovl, int evt, int mg)
{
    int next[6], n = 0, i;
    int pause = PAUSE_LOAD;
    const int b = board_of(ovl);
    s_n = 0;
#define NEXT(o) (n < 6 ? (void)(next[n++] = (o)) : (void)0)
    if (ovl == DLL_bootDll) {
        add_dir(DATADIR_EFFECT); add_dir(DATADIR_WIN); add_dir(DATADIR_GAMEMES); add_dir(DATADIR_MGCONST);
        if (GWLanguageGet() == 1) add_path("mess/board_e.dat");
        else if (GWLanguageGet() == 3) add_path("mess/board_f.dat");   /* French: the European disc's message file (GMPP01) */
        add_dir(DATADIR_TITLE);
        add_sound(0, -1); add_sound(-1, 0);
        NEXT(DLL_modeseldll);
    } else if (ovl == DLL_modeseldll) {
        NEXT(DLL_mentDll); NEXT(DLL_mgmodedll); NEXT(DLL_mpexDll);
    } else if (ovl == DLL_mentDll) {
        if (evt == 3) NEXT(DLL_option);
        else if (evt == 4) NEXT(DLL_present);
        else {
            /* the four characters are known when the last page is done: 5 MB of motions; the board's files are wanted by every choice of board */
            add_chars(s_mot);
            NEXT(s_boardOvl[GWSystem.board < 9 ? GWSystem.board : 0]);
        }
    } else if (ovl == DLL_instDll) {
        if (mg >= 0) NEXT(mgInfoTbl[mg].ovl);
        NEXT(DLL_resultDll);
    } else if (ovl == DLL_mstoryDll) {      /* event 0: board won, 1: board lost, 2: duel over, 20: back from the present room */
        static const s16 duel[5] = { DLL_m445Dll, DLL_m448Dll, DLL_m447dll, DLL_m446Dll, DLL_m449Dll };
        const int at = GWSystem.board < 5 ? GWSystem.board : 0;
        if (evt == 0 || evt == 2) NEXT(duel[at]);
        if (evt == 1) NEXT(s_boardOvl[at]);
        if (evt == 2) NEXT(DLL_present);
        NEXT(DLL_mentDll);
    } else if (ovl == DLL_mstory2Dll) {     /* Bowser's board: 0: entrance, 1: won, 2: lost, 3: duel over, 4: the end, 20: back from the present room */
        if (evt == 1 || evt == 3) NEXT(DLL_m450Dll);
        if (evt == 2) NEXT(DLL_w06Dll);
        if (evt == 3) NEXT(DLL_present);
        if (evt == 4) NEXT(DLL_staffDll);
        NEXT(evt == 3 || evt == 20 ? DLL_staffDll : DLL_mentDll);
    } else if (ovl == DLL_mstory3Dll) {
        NEXT(GWSystem.board == 5 ? DLL_mstory2Dll : DLL_mstoryDll); NEXT(back(1)); NEXT(DLL_mentDll);
    } else if (ovl == DLL_mpexDll) {
        add_chars(s_mot); add_dir(DATADIR_INST);
        NEXT(DLL_ztardll); NEXT(DLL_w20Dll); NEXT(DLL_w21Dll);
    } else if (ovl == DLL_mgmodedll) {
        add_chars(s_mot);
        if (mg >= 0) NEXT(mgInfoTbl[mg].ovl);
        NEXT(DLL_instDll);
    } else if (ovl == DLL_ztardll) {
        NEXT(DLL_m433Dll); NEXT(back(1));
    } else if (b >= 0) {
        pause = PAUSE_PLAY;
        if (mg >= 0) NEXT(mgInfoTbl[mg].ovl);
        NEXT(DLL_instDll);
        if (GWSystem.turn >= GWSystem.max_turn) NEXT(back(1));      /* the last turn: the closing results or the story */
        for (i = 0; i < n; i++) add_enter(next[i], 0);
        if (GWSystem.max_turn - GWSystem.turn < 5) add_dir(DATADIR_BLAST5);
        add_dir(DATADIR_BPAUSE); add_dir(DATADIR_BKOOPA); add_dir(DATADIR_BBATTLE); add_dir(DATADIR_BKOOPASUIT);
        add_dir(DATADIR_RESULT);
    } else {
        if (mg_of(ovl) >= 0) pause = PAUSE_PLAY;
        NEXT(back(1));                                              /* minigames, results, presents, options, staff roll: whoever called them */
        if (back(1) == DLL_resultDll || back(1) == DLL_instDll) NEXT(back(2));
        if (back(1) < 0) NEXT(DLL_modeseldll);
    }
#undef NEXT
    for (i = 0; i < n; i++) add_enter(next[i], 0);
    if (ovl == DLL_instDll || ovl == DLL_mentDll || ovl == DLL_mpexDll || ovl == DLL_mgmodedll) add_voices();
    for (i = 0; i < n && i < 3; i++) add_enter(next[i], 1);         /* files first, whatever fits is unpacked then, nearest scene first */
    return pause;
}

void port_load_plan_sink(PortLoadSet set, PortLoadTake take) { s_set = set; s_take = take; }

extern void HuDecodeRaw(void *src, void *dst, u32 size, s32 decodeType);
void port_load_unpack(const void *src, void *dst, unsigned size, int type) { HuDecodeRaw((void *)src, dst, size, type); }

static int trace(void)
{
    static int on = -1;
    if (on < 0) on = MP5_TEST_ENV("MP5_DVD_TRACE") != NULL;
    return on;
}

int port_load_take(int dir, int num, void *dst, unsigned size)
{
    const uint64_t t0 = mp5_hitch_t0();
    const int got = s_take && s_take((unsigned)dir, (unsigned)num, dst, size);
    if (trace()) fprintf(stderr, "[unp] frame %lld %d %d %u %s\n", host_frame(), dir, num, size, got ? "ahead" : "here");
    if (got) {
        DCFlushRange(dst, size);
        mp5_hitch_add(MP5_HC_DECODE, t0, size);
    }
    return got;
}

void port_load_hint_mg(int mg) { s_hint = mg; }

void port_load_plan(void)
{
    static u32 s_when;
    static int s_last[9] = { -2 };
    const u32 now = VIGetRetraceCount();
    int v[9], pause, i;
    if (now == s_when) return;
    s_when = now;
    if (omcurovl < 0) return;                 /* between two scenes: the list of the last one stands */
    if (omcurovl != s_last[0]) { s_hint = -1; s_mgBefore = (s16)GWSystem.mg_next; }
    v[0] = omcurovl;
    v[1] = (s16)GWSystem.mg_next;
    if (board_of(omcurovl) >= 0) {            /* what stands there at first is the last minigame, not the next */
        if (v[1] != s_mgBefore) s_mgBefore = -2;              /* the board has set it: from here on it counts */
        else v[1] = -1;
        if (s_hint >= 0) v[1] = s_hint;
    }
    if (v[1] > 62) v[1] = -1;
    v[2] = GWSystem.board;
    for (i = 0; i < 4; i++) v[3 + i] = chr(i);
    v[7] = GWSystem.max_turn - GWSystem.turn < 5 ? (GWSystem.turn >= GWSystem.max_turn ? 2 : 1) : 0;
    v[8] = omovlevtno;
    if (!memcmp(v, s_last, sizeof v)) return;
    memcpy(s_last, v, sizeof v);
    pause = build(v[0], v[8], v[1]);
    if (trace()) {
        fprintf(stderr, "[plan] frame %lld pause %d items %d\n", host_frame(), pause, s_n);
        for (i = 0; i < s_n; i++) {
            const PortLoadItem *q = &s_item[i];
            if (q->kind == PORT_LOAD_FILE) fprintf(stderr, "[plani] %s\n", q->path);
            else if (q->kind == PORT_LOAD_SOUND) fprintf(stderr, "[plani] sound %u %u\n", q->off, q->len);
            else fprintf(stderr, "[plani] unpack %d %u %u %s\n", q->dir, q->off, q->len, q->path);
        }
    }
    if (s_set) s_set(s_item, s_n, pause);
}
