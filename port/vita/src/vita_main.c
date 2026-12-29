/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Vita entry of the Mario Party 4 port (the role of Melee HD's platforms/vita-hd/src/main.c and of host/host_main.c on the PC):
 * log, config, clocks, core table, disc lookup, then the game's own main (game_main, src/game/main.c).  The OS / DVD / VI / PAD / GX pieces are the
 * runtime's (port/runtime) with the Vita specifics in vita_glue.c (link wraps) and vgx_host_vita_mp5.cpp (renderer). */
#include "vita_clocks.h"
#include "vita_cores.h"
#include "vita_log.h"
#include "vita_oom.h"
#ifndef MP5_BUILD_ID
#define MP5_BUILD_ID "nogit"   /* cmake passes the git short hash */
#endif
#include "vita_options.h"
#include "vita_pace.h"
#include "vita_pad_hw.h"
#include "vita_paths.h"
#include "vita_audio_sink.h"
#include "ui/ui.h"
#include "ui/boot.h"
#include "ui/settings_screen.h"
#include "mp5_settings.h"
#include "vita_disc_iso.h"
#include "vita_disc_find.h"
#include "vita_power.h"
#include "vita_lang.h"
#include "ui/ui_strings.h"
#include "vita_psvshell.h"
#include "launch_guard.h"   /* Safe Start / crash counting (P2) */
#include "vita_watchdog.h"   /* hang watch + freeze button (P5) */
#include "vita_sampler.h"   /* tk_prof: test-build sampler */
#include "vita_shots.h"   /* P10: [mark] lines, shot_at_s (test builds) */

#include "host.h"            /* port/runtime/host.h */
#include "../../include/port/test_env.h"
/* include/port/game_main.h (not included: the decomp's include/ directory shadows libc headers) */
int game_main(void);
int PortFrameBegin(void);
void PortFrameEnd(void);
#ifndef MELEE_VITA_RELEASE
extern void host_probe_frame(long long frame);
#endif
void mp5_report_pump(void);   /* vita_report.c */

#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/kernel/sysmem.h>

#include <psp2/io/dirent.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MP5_VITA_LIBC_HEAP_MB
/* newlib heap: MEM1 (MP5_MEM1_MB, 40 by default while the port grows; the console has 24) + ARAM 16 + game/vgx/musyx allocations; vitaGL/GXM sizes its own
 * pools from what the system has left after this (vgx_host_vita_mp5.cpp: reserve 40 MiB). */
#define MP5_VITA_LIBC_HEAP_MB 144
#endif
unsigned int _newlib_heap_size_user = MP5_VITA_LIBC_HEAP_MB * 1024u * 1024u;
/* The runtime shader compiler (libshacccg) recurses deeply; the default 256 KiB main-thread stack is not enough for it. */
int sceUserMainThreadStackSize = 4 * 1024 * 1024;

void mp5_vita_pad_use_script(int on);
extern void host_dvd_deliver(void);
extern void host_arq_deliver(void);
extern void melee_vita_install_terminate_handler(void) __attribute__((weak));
extern void port_fast_tls_init(void) __attribute__((weak));
extern void port_fast_tls_env(void) __attribute__((weak));
extern int port_fast_tls_status(void) __attribute__((weak));
extern int port_fast_tls_emutls_on(void) __attribute__((weak));
extern const char* port_fast_tls_reason(void) __attribute__((weak));
extern void port_envcache_report(void) __attribute__((weak));
extern void port_smallcopy_init(void) __attribute__((weak));
extern void port_vita_rend_arena_init(void) __attribute__((weak));
extern void port_vita_rend_arena_register_game(void) __attribute__((weak));
#ifdef MP5_PGO_GEN
extern void mp5_gcov_start(void);
extern void mp5_gcov_dump(void);
#endif

/* ---- disc: the folder holding sys/ and files/ (Dolphin's "Extract Entire Disc") ------------------------------------------------ */
static int is_dir(const char* p)
{
    SceIoStat st;
    return sceIoGetstat(p, &st) >= 0 && SCE_S_ISDIR(st.st_mode);
}
static int has_file(const char* p)
{
    SceIoStat st;
    return sceIoGetstat(p, &st) >= 0;
}
static int disc_ok(const char* dir)
{
    char p[256];
    snprintf(p, sizeof p, "%s/files", dir);
    if (!is_dir(p)) return 0;
    snprintf(p, sizeof p, "%s/sys", dir);
    return is_dir(p);
}
/* config.txt `disc_root=<dir>` first, then the standard places. */
static const char* find_disc_dir(void)
{
    static const char* const k_dirs[] = { MP5_DISC_DIR_GAME, MP5_DISC_DIR_ROOT, MP5_DISC_DIR_UMA0, MP5_DISC_DIR_IMC0 };
    const char* cfg = melee_cfg_get("disc_root");
    unsigned i;
    if (cfg && disc_ok(cfg)) return cfg;
    for (i = 0; i < sizeof k_dirs / sizeof k_dirs[0]; ++i)
        if (disc_ok(k_dirs[i])) return k_dirs[i];
    return NULL;
}

/* A disc dump of any common format: the one the first-run probe chose (vita_disc_find.c looks by contents in ux0:data/mp4, ux0:data, ux0:download, uma0: / imc0:),
 * else look again now (config.txt `disc_iso=<file>` first). */
static const char* find_disc_iso(void)
{
    const char* c = mp5_ui_disc_image();
    const Mp5DFound* f;
    if (c) return c;
    f = mp5_disc_find();
    return f->res == MP5_FIND_OK ? f->path : NULL;
}

/* ---- frame loop hooks (include/port/game_main.h) -------------------------------------------------------------------------------- */
static long long s_autoexit;

/* V2a scene hooks, polled from the current overlay (omcurovl; module names from ovl_table.h, same order as OMOVL): title scene = bootdll,
 * board / minigame loops (wNN boards, mNNN minigames, mg* helpers) run their own frame loops: no stall screens then. */
extern int omcurovl;
#define DLL(name) #name,
static const char* const s_ovl_names[] = {
#include "../../../include/ovl_table.h"   /* the game's include/ is not on mp5_vita's path */
    0
};
#undef DLL
static long long s_nframe;
extern unsigned mp5net_game_step_end(unsigned frame, int always);   /* net/mp5net_game.c */
extern void mp5_padmap_title(int up);   /* pad_map.c */
extern void port_touch_play(int minigame);   /* runtime/touch_pick.c */
static void poll_scene_hooks(void)
{
    static int last = -2;
    const int ovl = omcurovl;
    unsigned n = 0;
    if (ovl == last) return;
    if (last >= 0 && (unsigned) last < sizeof s_ovl_names / sizeof s_ovl_names[0] - 1u) mp5_mem_tick(s_nframe, s_ovl_names[last], 1);   /* the scene being left, at its fullest */
    last = ovl;
    while (s_ovl_names[n]) ++n;
    if (ovl >= 0 && (unsigned) ovl < n) {
        const char* nm = s_ovl_names[ovl];
        const int title = !strcasecmp(nm, "bootDll");
        const int loop = (nm[0] == 'w' && nm[1] >= '0' && nm[1] <= '9') || (nm[0] == 'm' && nm[1] >= '0' && nm[1] <= '9') || !strncmp(nm, "mg", 2);
        mp5_titleart_scene(title ? MP5_TITLEART_SCENE_TITLE : MP5_TITLEART_SCENE_OTHER);
        mp5_padmap_title(title);
        port_touch_play(nm[0] == 'm' && nm[1] >= '0' && nm[1] <= '9');
        mp5_ui_scene(loop);
    } else {
        mp5_titleart_scene(MP5_TITLEART_SCENE_OTHER);
        mp5_padmap_title(0);
        port_touch_play(0);
        mp5_ui_scene(0);
    }
}
int PortFrameBegin(void)
{
    if (host_quit_requested()) return 0;
    if (s_autoexit > 0 && s_nframe >= s_autoexit) { melee_vita_log_boot("[boot] MP5_AUTOEXIT_FRAMES reached (%lld)", s_nframe); return 0; }
    return 1;
}
void PortFrameEnd(void)
{
    ++s_nframe;
    mp5_marks_set_frame(s_nframe);
#ifndef MELEE_VITA_RELEASE
    host_probe_frame(s_nframe);   /* test builds: MP5_TEST_MG_DIRECT / MP5_TEST_OVL / MP5_TEST_TURNS / MP5_TEST_UNLOCK */
#endif
    mp5net_game_step_end((unsigned) s_nframe, 0);   /* a multiplayer session: this step's checksum, sent with the next PADRead */
    mp5_shots_frame();   /* test builds: shot_at_s pictures (no-op in release) */
    mp5_watchdog_frame();         /* hang watch: a frame is a sign of life */
    mp5_report_pump();            /* P6: sends a waiting problem report once Online is live and signed in (does nothing before) */
    melee_launch_guard_frame();   /* after 300 pictures the launch-guard file is removed (a close during play is never counted) */
    if (s_nframe == 1) mp5_ui_game_ready();
    poll_scene_hooks();
    mp5_mem_tick(s_nframe, omcurovl >= 0 && (unsigned) omcurovl < sizeof s_ovl_names / sizeof s_ovl_names[0] - 1u ? s_ovl_names[omcurovl] : "?", 0);
    host_dvd_deliver();
    host_arq_deliver();
    if (s_nframe == 1 || s_nframe % 600 == 0) {   /* (the per-second [stat] line is vita_pace.c's) */
        unsigned frames, late;
        mp5_vita_pace_stats(&frames, &late);
        melee_vita_log_info("frame %lld (retrace %lld; %u retraces, %u late)", s_nframe, host_frame(), frames, late);
    }
#ifdef MP5_PGO_GEN
    if (s_nframe > 0 && (s_nframe % 600) == 0) mp5_gcov_dump();
#endif
}

/* stderr -> log.txt: the runtime and the pad script report through fprintf(stderr) (OSPanic text, "[pad] script finished", ...), which the console drops */
static char s_errline[400];
static size_t s_errn;
static volatile int s_errlock;
static int err_write(void* cookie, const char* buf, int n)
{
    int i = 0;
    (void) cookie;
    if (n <= 0) return 0;
    while (i < n) {
        char flush_line[400];
        int do_flush = 0;
        while (__atomic_exchange_n(&s_errlock, 1, __ATOMIC_ACQUIRE)) sceKernelDelayThread(50u);
        while (i < n) {
            const char c = buf[i++];
            if (c == '\n' || s_errn + 1 >= sizeof s_errline) {
                if (s_errn) {
                    s_errline[s_errn] = 0;
                    memcpy(flush_line, s_errline, s_errn + 1);
                    do_flush = 1;
                }
                s_errn = 0;
                if (c != '\n') s_errline[s_errn++] = c;
                if (do_flush) break;
            } else {
                s_errline[s_errn++] = c;
            }
        }
        __atomic_store_n(&s_errlock, 0, __ATOMIC_RELEASE);
        if (do_flush) {
            melee_vita_log_boot("[stderr] %s", flush_line);
            mp5_mark_from_stderr(flush_line);
        }
    }
    return n;
}
static void redirect_stderr(void)
{
    FILE* f = funopen(NULL, NULL, err_write, NULL, NULL);
    if (f) { setvbuf(f, NULL, _IONBF, 0); stderr = f; }
}

int main(void)
{
    const char* dir;
    const char* iso = NULL;
    int rc, use_iso = 0;
    if (port_fast_tls_init) port_fast_tls_init();
    (void) melee_vita_log_start();
#ifdef MP5_PGO_GEN
    mp5_gcov_start();
    atexit(mp5_gcov_dump);
#endif
    if (melee_vita_install_terminate_handler) melee_vita_install_terminate_handler();   /* (weak, absent: a handler that exits would only hide the crash dump) */
    melee_vita_log_boot("Mario Party 4 (Vita port): process entered (libc heap %u MiB, title MP4V00001)", (unsigned) MP5_VITA_LIBC_HEAP_MB);
    melee_vita_log_boot("build %s %s", MP5_BUILD_ID, __DATE__);
    mp5_boot_mark("process entered, log up");
    redirect_stderr();
    mp5_config_load();
    melee_vita_log_set_sync(melee_cfg_int("MP5_LOG_SYNC", 0));
    port_sampler_boot();   /* test builds: MP5_SAMPLER=1 starts the on-device sampler (vita_sampler.h); an empty stub in release */
    /* player settings (ux0:data/mp4/config.ini): the clock / core / pacing choices reach the platform layer through the environment, before the clocks start */
    mp5s_load();
    mp5s_apply_env();
    {
        /* Settings `lang` (en | fr, only fr on the European disc): the game's language number (GwLanguage, read by ResetGameStat) and the port's UI */
        int lang = mp5_lang_init();
        extern short GwLanguage;   /* game/gamework_data.h: s16 */
        GwLanguage = (short) lang;
        mp5_ui_lang_set(lang);
    }
    mp5_boot_mark("config.txt, settings and language read");
    /* Clock Speed = 500 MHz (the default): 500 MHz through a PSVshellPlus profile (restarts the app once when it was just written); then the clock request / measurement */
    (void) mp5_psvshell_ensure();
    mp5_boot_mark("PSVshell profile checked");
    /* the runtime's clock is the host's (virtual unless MP5_CLOCK=real): the console runs in real time, paced by mp5_vita_pace_wait */
    setenv("MP5_CLOCK", "real", 1);
    /* Launch guard / Safe Start (L+R held at start, a previous start that never showed 300 pictures, or MP5_SAFE_START=1): sets the switches
     * it turns off through the environment, so it runs after the config/settings and the PSVshell restart (that restart is not a failed start) and
     * before the clocks and cores read them */
    (void) melee_launch_guard_begin(melee_launch_guard_boot_lr_held());
    if (port_fast_tls_env) port_fast_tls_env();   /* GXV_FAST_TLS=0 from config.txt or Safe Start */
    if (port_fast_tls_status) {
        const int st = port_fast_tls_status();
        melee_vita_log_boot("fasttls: %s%s%s",
                            st == 1 ? (port_fast_tls_emutls_on && port_fast_tls_emutls_on()
                                       ? "on (__getreent, pte_osTlsGetValue, __emutls_get_address)"
                                       : "on (__getreent, pte_osTlsGetValue)")
                                    : st == 2 ? "off (GXV_FAST_TLS=0)" : "off (layout check failed: ",
                            st == 3 && port_fast_tls_reason ? port_fast_tls_reason() : "", st == 3 ? ")" : "");
    }
    if (port_envcache_report) port_envcache_report();
    if (port_smallcopy_init) port_smallcopy_init();
    if (melee_launch_guard_mode() == MELEE_LAUNCH_SAFE) setenv("GXV_REND_ARENA", "0", 0);
    if (port_vita_rend_arena_init) port_vita_rend_arena_init();
    if (port_vita_rend_arena_register_game) port_vita_rend_arena_register_game();
    mp5_oom_init();   /* out of C heap: caches and a reserve are given back, then a screen and a log (never std::terminate from operator new) */
    mp5_boot_mark("launch guard armed");
    /* keep-awake: before the renderer is brought up (the shader compile and the first scene take a while).  Not earlier than the launch guard: its threads
     * call melee_cores_mask, which reads core3 / GXV_CORE3 once for good, and Safe Start sets those two switches through the environment just above. */
    mp5_power_start();
    mp5_boot_mark("keep-awake and power threads started");
    /* 500 MHz ARM (444 when refused), GPU 222, bus 222, crossbar 166 */
    mp5_clocks_start();
    melee_cores_init();
    mp5_boot_mark("clocks requested (ARM request follows at +1 s), cores initialised");
    { void melee_cores_log_table_to_log(void); melee_cores_log_table_to_log(); }
    /* Core 0 is the game thread's; it pins itself before anything else runs (every other thread of the table asks melee_cores_mask). */
    sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), melee_cores_mask(MELEE_ROLE_GAME));
    /* hold SELECT + START while the game starts: the Settings screen, before anything else (a wrong picture or layout choice can be undone without the game).
     * L + R at start is Safe Start (launch_guard.h); the in-game Settings stay on Y in Options and in the multiplayer hub. */
    {
        int status_set = 0;
        if (mp5_settings_screen_wanted()) {
            mp5s_status st;
            (void) mp5_clocks_wait_decided();
            st.known = 1; st.arm_mhz = mp5_measure_arm_mhz(); st.gpu_mhz = scePowerGetGpuClockFrequency(); st.psvshell = mp5_psvshell_present();
            st.fourth_core = mp5s_get(MP5S_CORE4) == 0 ? melee_cores_probe_fourth() : 0; st.pstv = sceKernelIsPSVitaTV() > 0;
            mp5s_set_status(&st);
            status_set = 1;
            mp5_settings_screen_run();
            mp5s_apply_env();
        }
        mp5_ui_start();
        mp5_boot_mark("boot screen up");
        if (!status_set) {   /* what the About page of Settings reports (runs while the boot screen is already live) */
            mp5s_status st;
            (void) mp5_clocks_wait_decided();
            st.known = 1; st.arm_mhz = mp5_measure_arm_mhz(); st.gpu_mhz = scePowerGetGpuClockFrequency(); st.psvshell = mp5_psvshell_present();
            st.fourth_core = mp5s_get(MP5S_CORE4) == 0 ? melee_cores_probe_fourth() : 0; st.pstv = sceKernelIsPSVitaTV() > 0;
            mp5s_set_status(&st);
        }
    }
    mp5_ui_stage(MP5_UI_STAGE_DISC);
    if (melee_launch_guard_mode() == MELEE_LAUNCH_SAFE && !mp5_ui_error(BUI_ERR_SAFE_START, melee_launch_guard_detail(), 1)) {   /* notice: Start / Exit */
        melee_launch_guard_disarm();
        mp5_ui_shutdown();
        melee_vita_log_stop();
        sceKernelExitProcess(0);
        return 0;
    }
    mp5_vita_pad_init();
    mp5_boot_mark("pad init");
    { port_audio_sink sink = port_vita_audio_sink(); port_audio_set_sink(&sink); }

    /* first-run checks (V2a): disc / libshacccg / save folder; it shows the error screen itself */
    melee_launch_guard_pause();   /* first-run / disc-prep screens wait for the player: a close there is not a failed start */
    if (mp5_ui_firstrun_check()) {
        melee_vita_log_err("[boot] first-run check failed or the player chose Exit (see the screen text above in this log)");
        melee_launch_guard_disarm();   /* a deliberate stop, not a crash */
        mp5_ui_shutdown();
        melee_vita_log_stop();
        sceKernelExitProcess(-1);
        return -1;
    }
    melee_launch_guard_resume();
    /* disc: an extracted folder, or a raw ISO (disc_source=iso|folder in config.txt forces one) */
    {
        const char* want = melee_cfg_get("disc_source");
        const int force_iso = want && !strcmp(want, "iso"), force_dir = want && !strcmp(want, "folder");
        dir = force_iso ? NULL : (mp5_ui_disc_root() ? mp5_ui_disc_root() : find_disc_dir());
        iso = force_dir ? NULL : find_disc_iso();
        use_iso = !dir && iso;
    }
    if (!dir && !iso) {
        melee_launch_guard_disarm();
        mp5_ui_shutdown();
        melee_vita_log_err("[boot] no disc: expected the player's own GMPE01 (USA) or GMPP01 (EUR) disc as %s (raw image) or the extracted folder (sys/ and files/) in %s, %s or disc_root= / disc_iso= in config.txt",
                           MP5_DISC_ISO, MP5_DISC_DIR_GAME, MP5_DISC_DIR_ROOT);
        melee_vita_log_stop();
        sceKernelDelayThread(3u * 1000u * 1000u);
        sceKernelExitProcess(-1);
        return -1;
    }
    if (use_iso) {
        if (mp5_disc_iso_open(iso) < 0) {
            melee_launch_guard_disarm();
            mp5_ui_shutdown();
            melee_vita_log_stop();
            sceKernelDelayThread(3u * 1000u * 1000u);
            sceKernelExitProcess(-1);
            return -1;
        }
        melee_vita_log_boot("[boot] disc image: %s", iso);
        { unsigned char* b = NULL; unsigned n = 0;   /* the loading screen's picture: opening.bnr from the image */
          if (mp5_disc_iso_read_file("opening.bnr", &b, &n) == 0) { mp5_ui_set_banner_bytes(b, n); free(b); } }
    } else {
        melee_vita_log_boot("[boot] disc folder: %s", dir);
    mp5_boot_mark("disc found");
        host_set_disc_path(dir);
        mp5_ui_load_banner();
    }
    /* saves: ux0:data/mp4/save/slotA/ (.gci files; the runtime's CARD file backend) */
    sceIoMkdir(MELEE_HD_ROOT, 0777); sceIoMkdir(MELEE_HD_SAVE_DIR, 0777);
    host_set_save_dir(MELEE_HD_SAVE_DIR);
    {   /* test builds: MP5_TEST_SAVE_DIR=<dir> keeps a scripted run away from the player's save; MP5_TEST_SAVE_FRESH=1 empties that dir first */
        const char* t = MP5_TEST_ENV("MP5_TEST_SAVE_DIR");
        if (t && *t) {
            extern void host_test_save_reset(void);   /* card_host.c */
            host_set_save_dir(t);
            host_test_save_reset();
        }
    }
    melee_vita_log_boot("[boot] saves: %s", MELEE_HD_SAVE_DIR);
#ifndef MELEE_VITA_RELEASE   /* a release must not answer the pad from a script left over from a test build */
    /* scripted pad (test drive without hands): ux0:data/mp4/input.txt, same format as the host build's --pad-script */
    {
        const char* script = melee_cfg_get("pad_script");
        if (!script && has_file(MELEE_HD_ROOT "/input.txt")) script = MELEE_HD_ROOT "/input.txt";
        if (script && has_file(script)) {
            extern void host_pad_load_script(const char* path);
            host_pad_load_script(script);
            mp5_vita_pad_use_script(1);
            melee_vita_log_boot("[boot] scripted pad: %s", script);
        }
    }
#endif
    s_autoexit = melee_cfg_int("MP5_AUTOEXIT_FRAMES", 0);

    mp5_boot_mark("disc, banner and saves ready");
    mp5_ui_stage(MP5_UI_STAGE_GAME);
    mp5_watchdog_start();   /* hang watch (45 s note, 240 s FATAL line, question to the player, MP5_WATCHDOG_DUMP); on by default */
    melee_vita_log_boot("[boot] entering game_main");
    mp5_boot_mark("entering game_main (renderer and the game start)");
    rc = game_main();
    melee_vita_log_boot("[boot] game_main returned %d after %lld frames", rc, s_nframe);
    melee_launch_guard_disarm();   /* the game ended by itself (the player quit): not a failed start */
    mp5_ui_shutdown();
#ifdef MP5_PGO_GEN
    mp5_gcov_dump();
#endif
    {
        extern int host_card_sleep_barrier(unsigned ms) __attribute__((weak));
        if (host_card_sleep_barrier) (void) host_card_sleep_barrier(5000u);   /* a save still being written */
    }
    melee_vita_log_stop();
    sceKernelExitProcess(rc);
    return rc;
}


static void emit(const char* line) { melee_vita_log_info("%s", line); }
void melee_cores_log_table_to_log(void) { melee_cores_log_table(emit); }
