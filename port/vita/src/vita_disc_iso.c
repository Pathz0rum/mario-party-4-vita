/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The disc from the player's own dump (ISO / GCM / NKit ISO / CISO / GCZ / WIA / RVZ, found by mp5_dfind): the runtime's dvd_host.c serves an extracted folder only, so on the Vita the DVD entry points are
 * link wraps (-Wl,--wrap=...): with an ISO opened they answer from the image's file system table (FST), otherwise they pass straight to the runtime's own
 * functions (__real_*).  Model: Melee HD's disc.c (FST over an ISO).
 *   - Entry numbers are the FST's own indices (what the retail DVDConvertPathToEntrynum returns), DVDFileInfo.startAddr = entry + 1 as in dvd_host.c.
 *   - Reads are synchronous (sceIoPread, 64-bit offsets); asynchronous reads copy at once and complete with the callback from the next retrace
 *     (host_dvd_deliver, called by the wrapped VIWaitForRetrace), exactly like dvd_host.c, so the game's bookkeeping after posting a read is unchanged.
 *   - Paths resolve case-insensitively by walking the FST directories.
 * GameCube image: boot.bin at 0, magic 0xC2339F3D at 0x1C, FST offset / size at 0x424 / 0x428 (byte offsets, big endian). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <dolphin.h>
#include "host.h"
extern int host_card_session_active(void);
#include "vita_log.h"
#include "vita_options.h"
#include "vita_paths.h"
#include "vita_disc_iso.h"
#include "vita_disc_retry.h"
#include "vita_fst_check.h"
#include "vita_disc_cache.h"
#include "vita_bigmem.h"
#include "vita_disc_cache.c"   /* compiled into this file: the glue library lists vita_disc_iso.c only (no CMake edit needed for a new source) */
#include "disc/mp5_dimg.h"
#include "disc/mp5_dol_read.h"
#include "disc/mp5_dworker.h"
#include "disc/mp5_dahead.h"
#include "port/load_plan.h"
#include "ui/boot.h"

#include <psp2/io/fcntl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#ifdef __vita__
#include <malloc.h>
extern unsigned int _get_vita_heap_size(void) __attribute__((weak));
extern unsigned int _newlib_heap_size_user __attribute__((weak));
#endif

int strncasecmp(const char*, const char*, size_t);
extern int mp5_ui_error(int err, const char* detail, int can_continue);   /* ui/boot_vita.c: modal screen, 1 = continue (Try again), 0 = exit */

static SceUID s_fd = -1;
static unsigned char* s_fst;
static uint32_t s_nent, s_fst_size;
static const char* s_names;
static char s_iso_path[304];
static int s_active;
static unsigned s_reads;
static unsigned long long s_bytes;
static Mp5DImg* s_img;            /* the image behind the plain disc: every read of the disc goes through it */
static Mp5DWorker* s_dw;          /* the disc thread (all image formats) */
static int s_quiet;               /* read-ahead: one try, no retries, no screen */
static uint64_t s_file_size;
#define RA_BUF_SIZE (512u << 10)  /* 512 KiB sequential read-ahead window for uncached images (ISO / NKit / CISO) */
#define RA_SEQ_THRESHOLD (64u << 10)
static unsigned char* s_ra_buf;
static uint64_t s_ra_off, s_ra_last_end, s_ra_seq_bytes, s_disc_size;
static size_t s_ra_len;
static uint32_t s_ra_entry = ~0u;
static uint32_t s_snd_ent = ~0u;  /* the sound bank file: 36 MB, read in pieces that are always the same; each piece is a cache entry of its own */
#define SND_KEY(off) (0x80000000u | (uint32_t) (off))
#define SND_PIECE_MIN 1024u
#define SYNC_COPY_MAX (64u << 10)  /* an asynchronous read that the cache can answer: larger ones are copied on the disc thread, not in the middle of a picture */

static uint32_t be32(const unsigned char* p) { return (uint32_t) p[0] << 24 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 8 | p[3]; }
static const unsigned char* ent(uint32_t i) { return s_fst + (size_t) i * 12u; }
static int ent_is_dir(uint32_t i) { return ent(i)[0] != 0; }
static uint32_t ent_name_off(uint32_t i) { const unsigned char* e = ent(i); return (uint32_t) e[1] << 16 | (uint32_t) e[2] << 8 | e[3]; }
static const char* ent_name(uint32_t i) { return s_names + ent_name_off(i); }
static uint32_t ent_a(uint32_t i) { return be32(ent(i) + 4); }   /* file: byte offset on the disc; dir: parent index */
static uint32_t ent_b(uint32_t i) { return be32(ent(i) + 8); }   /* file: length; dir: index after its last child */

/* one read from the file: > 0 bytes (at most 1 MiB pieces: the game thread yields between them), 0 at the end, < 0 error */
extern void mp5_watchdog_note_progress(void) __attribute__((weak));   /* vita_watchdog.c (P5): a disc read is a sign of life */
static int raw_read(void* ctx, void* out, size_t n, uint64_t off)
{
    const size_t chunk = n > (1u << 20) ? (1u << 20) : n;
    int r;
    (void) ctx;
    if (s_fd < 0) return -1;
    if (mp5_watchdog_note_progress) mp5_watchdog_note_progress();
    r = sceIoPread(s_fd, out, chunk, (SceOff) off);
    if (r == 0 && chunk && off < s_file_size) return -1;   /* nothing, inside the file: the card is not answering (a dead handle after sleep), not "the image ends here" */
    return r;
}

/* reads during play: retries, then the Try again / Exit screen (vita_disc_retry.h).  The screen belongs to the game thread: from the disc thread the question is handed over. */
static Mp5DiscRetryStats s_retry;
static void retry_reopen(void* ctx)
{
    int fd;
    (void) ctx;
    if (s_fd >= 0) sceIoClose(s_fd);
    fd = sceIoOpen(s_iso_path, SCE_O_RDONLY, 0);
    s_fd = fd;
    if (fd < 0) melee_vita_log_err("[iso] cannot re-open %s (0x%08X)", s_iso_path, (unsigned) fd);
}
static void retry_sleep(unsigned ms) { sceKernelDelayThread(ms * 1000u); }
static unsigned retry_now_ms(void) { return (unsigned) (sceKernelGetProcessTimeWide() / 1000u); }
static int ui_ask_game_thread(void* ctx, const char* detail) { (void) ctx; return mp5_ui_error(BUI_ERR_DISC_READ, detail, 1); }
static int retry_ask(void* ctx, const char* detail)
{
    (void) ctx;
    if (s_dw && mp5_dw_on_worker(s_dw)) return mp5_dw_ask(s_dw, detail);
    return mp5_ui_error(BUI_ERR_DISC_READ, detail, 1);
}
static void retry_log(const char* line) { melee_vita_log_err("%s", line); }
static const Mp5DiscRetryOps k_retry_ops = { NULL, raw_read, retry_reopen, retry_sleep, retry_now_ms, retry_ask, retry_log };

/* the image's view of the file: exactly n bytes, with the retry policy; giving up closes the game (it cannot go on without its disc) */
static int img_io_read(void* ctx, void* out, size_t n, uint64_t off)
{
    int r;
    (void) ctx;
    if (s_quiet) {                       /* read-ahead: a failure here is not worth a screen, the real read will ask */
        unsigned char* o = (unsigned char*) out;
        while (n) { const int g = raw_read(NULL, o, n, off); if (g <= 0) return g == 0 ? MP5_DIMG_EOF : MP5_DIMG_IOERR; o += g; off += (uint64_t) g; n -= (size_t) g; }
        return 0;
    }
    r = mp5_disc_retry_read(&k_retry_ops, &s_retry, out, n, off);
    if (r == -1) {
        melee_vita_log_err("[iso] disc image unreadable (%u retries, %u screens): exiting", s_retry.retries, s_retry.screens);
        melee_vita_log_flush();
        sceKernelExitProcess(0);
    }
    return r == 0 ? 0 : (r == -2 ? MP5_DIMG_EOF : MP5_DIMG_IOERR);
}
static uint64_t img_now_us(void) { return (uint64_t) sceKernelGetProcessTimeWide(); }

/* the disc thread's two jobs on the image */
static int dw_read(void* ctx, void* out, size_t n, uint64_t off) { (void) ctx; return mp5_dimg_read(s_img, out, n, off); }
static int dw_ahead_read(void* ctx, void* out, size_t n, uint64_t off, int quiet)
{
    int r;
    (void) ctx;
    s_quiet = quiet; r = mp5_dimg_read(s_img, out, n, off); s_quiet = 0;
    if (quiet && r == MP5_DIMG_IOERR) retry_reopen(NULL);       /* the handle may be dead after a sleep; the next try, or the game's own read, finds a new one */
    return r;
}
static int dw_prefetch(void* ctx, uint64_t off)
{
    int r;
    (void) ctx;
    s_quiet = 1; r = mp5_dimg_prefetch(s_img, off); s_quiet = 0;
    return r;
}

/* a read of the plain disc that returns when the bytes are there (game thread or any other: the disc thread does the work for compressed images) */
/* A read of the plain disc failed and the card is not the reason (the retry layer has already given up on those and closed the game): the image decodes wrongly (a damaged download or
 * copy), ends early, or a block could not be allocated.  The game cannot go on without those bytes, and handing it a failed read would leave it waiting forever: say what is wrong, exit. */
static void disc_fail(int code, uint64_t off)
{
    char detail[96];
    snprintf(detail, sizeof detail, "disc offset 0x%llX: %s", (unsigned long long) off, code == MP5_DIMG_CORRUPT ? "block does not decode" : code == MP5_DIMG_EOF ? "past the end of the file" : "read failed");
    melee_vita_log_err("[iso] %s", detail);
    (void) mp5_ui_error(code == MP5_DIMG_CORRUPT ? BUI_ERR_DISC_DAMAGED : code == MP5_DIMG_EOF ? BUI_ERR_DISC_TRUNCATED : BUI_ERR_DISC_READ, detail, 0);
    melee_vita_log_flush();
    sceKernelExitProcess(0);
}

static int disc_read_key(void* out, size_t n, uint64_t off, uint32_t key, uint32_t key_len)
{
    int r;
    if (s_dw && !mp5_dw_on_worker(s_dw)) {
        Mp5DWReq rq;
        memset(&rq, 0, sizeof rq);
        rq.out = out; rq.n = n; rq.off = off; rq.key = key; rq.key_len = key_len;
        mp5_dw_post(s_dw, &rq);
        r = mp5_dw_wait(s_dw, &rq);
    } else r = mp5_dimg_read(s_img, out, n, off);
    if (r < 0 && !(s_dw && mp5_dw_on_worker(s_dw))) disc_fail(r, off);   /* (does not return) */
    return r == 0 ? 0 : -1;
}
static int disc_read(void* out, size_t n, uint64_t off) { return disc_read_key(out, n, off, 0, 0); }
static int pread_retry(void* out, size_t n, uint64_t off) { return disc_read(out, n, off); }
static int pread_all(void* out, size_t n, uint64_t off) { return disc_read(out, n, off); }

/* Coalesce sustained sequential reads (>= 64 KiB within the same FST entry) into 512 KiB card reads when no disc worker is active. */
static int ra_read(uint32_t entry, void* out, size_t n, uint64_t off)
{
    const uint64_t orig_off = off;
    const size_t orig_n = n;
    int is_seq;
    if (!s_ra_buf || s_dw) return disc_read(out, n, off);
    is_seq = (s_ra_seq_bytes != 0 && s_ra_entry == entry && s_ra_last_end == orig_off);
    s_ra_entry = entry;
    s_ra_seq_bytes = is_seq ? (s_ra_seq_bytes + (uint64_t) orig_n) : (uint64_t) orig_n;
    s_ra_last_end = orig_off + (uint64_t) orig_n;
    if (s_ra_len && off >= s_ra_off && off < s_ra_off + s_ra_len) {
        const size_t have = (size_t) (s_ra_off + s_ra_len - off);
        const size_t take = n < have ? n : have;
        memcpy(out, s_ra_buf + (off - s_ra_off), take);
        out = (unsigned char*) out + take;
        off += take;
        n -= take;
        if (n == 0) return 0;
    }
    if (is_seq && s_ra_seq_bytes >= RA_SEQ_THRESHOLD && n < RA_BUF_SIZE && off < s_disc_size) {
        const uint64_t rem = s_disc_size - off;
        const size_t fill = rem > RA_BUF_SIZE ? RA_BUF_SIZE : (size_t) rem;
        if (fill >= n) {
            if (disc_read(s_ra_buf, fill, off) < 0) {
                s_ra_len = 0; s_ra_seq_bytes = 0;
                return -1;
            }
            s_ra_off = off;
            s_ra_len = fill;
            memcpy(out, s_ra_buf, n);
            return 0;
        }
    }
    if (disc_read(out, n, off) < 0) {
        s_ra_len = 0; s_ra_seq_bytes = 0;
        return -1;
    }
    return 0;
}

static uint64_t iso_clamp_cache_budget(int req_mb)
{
    if (req_mb <= 0) return 0u;
    uint64_t budget = (uint64_t) req_mb << 20;
#ifdef __vita__
    const uint64_t reserve = 24u << 20;
    const uint64_t floor_budget = 8u << 20;
    uint64_t total_heap = 0;
    if (_get_vita_heap_size) {
        total_heap = (uint64_t) _get_vita_heap_size();
    }
    if (total_heap == 0 && &_newlib_heap_size_user) {
        total_heap = (uint64_t) _newlib_heap_size_user;
    }
    const struct mallinfo mi = mallinfo();
    uint64_t avail = 0;
    if (total_heap > (uint64_t) mi.uordblks) {
        avail = total_heap - (uint64_t) mi.uordblks;
    } else {
        avail = (uint64_t) mi.fordblks;
    }
    /* OSInit() (48 MiB MEM1) and ARInit() (16 MiB ARAM) allocate from the newlib heap
     * inside game_main(); account for them when sizing the cache before they run (not when they have their own memory blocks). */
    if (!mp5_big_blocks_on() && (uint64_t) mi.uordblks < (48u << 20)) {
        const uint64_t unalloc_runtime = 64u << 20;
        avail = (avail > unalloc_runtime) ? (avail - unalloc_runtime) : 0u;
    }
    if (avail <= reserve) return 0u;
    uint64_t max_budget = avail - reserve;
    if (max_budget < floor_budget) max_budget = floor_budget;
    if (budget > max_budget) budget = max_budget;
#endif
    return budget;
}

static void mp5_disc_iso_preload_defaults(void);
static int iso_dol_read(unsigned off, void* dst, unsigned n);
static int iso_lookup(const char* path);
static void iso_plan_set(const PortLoadItem* it, int n, int pause_ms);
static void pend_mtx_ensure_init(void);
static void pend_mtx_destroy(void);
static void reset_async_queue(void);
int mp5_disc_iso_open(const char* path)
{
    unsigned char hdr[0x440];
    uint32_t fst_off, fst_sz;
    SceIoStat st;
    int fd;
    Mp5DImgIO io;
    char why[200];
    Mp5DImgOpen ro;
    if (s_active) return 0;
    fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) { melee_vita_log_err("[iso] cannot open %s (0x%08X)", path, (unsigned) fd); return -1; }
    s_fd = fd;
    snprintf(s_iso_path, sizeof s_iso_path, "%s", path);
    memset(&st, 0, sizeof st);
    sceIoGetstat(path, &st);
    s_file_size = st.st_size > 0 ? (uint64_t) st.st_size : 0u;
    io.ctx = NULL; io.read = img_io_read;
    {
        const int mb = melee_cfg_int("MP5_GROUP_CACHE_MB", 8);   /* decoded blocks of a compressed image (RVZ / GCZ / WIA) */
        ro = mp5_dimg_open(&s_img, &io, s_file_size, mb > 0 ? (uint64_t) mb << 20 : 0u, img_now_us, why, sizeof why);
    }
    if (ro != MP5_DIMG_OK) { melee_vita_log_err("[iso] %s: cannot be opened as a disc image (%d): %s", path, (int) ro, why); goto fail; }
    if (mp5_dimg_read(s_img, hdr, sizeof hdr, 0) < 0) { melee_vita_log_err("[iso] cannot read the header of %s", path); goto fail; }
    if (be32(hdr + 0x1C) != 0xC2339F3Du) { melee_vita_log_err("[iso] %s is not a GameCube disc image (magic %08X at 0x1C)", path, (unsigned) be32(hdr + 0x1C)); goto fail; }
    fst_off = be32(hdr + 0x424); fst_sz = be32(hdr + 0x428);
    if (!fst_off || fst_sz < 12 || fst_sz > (8u << 20)) { melee_vita_log_err("[iso] bad FST (offset 0x%X size 0x%X)", (unsigned) fst_off, (unsigned) fst_sz); goto fail; }
    s_fst = (unsigned char*) malloc(fst_sz + 1u);
    if (!s_fst) goto fail;
    if (mp5_dimg_read(s_img, s_fst, fst_sz, fst_off) < 0) { melee_vita_log_err("[iso] cannot read the FST"); goto fail; }
    s_fst[fst_sz] = 0;
    {
        char fw[160];
        if (mp5_fst_validate(s_fst, fst_sz, mp5_dimg_disc_size(s_img), fw, sizeof fw) < 0) { melee_vita_log_err("[iso] bad FST: %s", fw); goto fail; }
    }
    s_nent = ent_b(0);
    if (s_nent < 2 || (size_t) s_nent * 12u >= fst_sz) { melee_vita_log_err("[iso] bad FST entry count %u", (unsigned) s_nent); goto fail; }
    s_fst_size = fst_sz;
    s_names = (const char*) s_fst + (size_t) s_nent * 12u;
    melee_vita_log_boot("[iso] %s: %s image, %u FST entries, FST %u bytes at 0x%X, disc %llu MiB (file %llu MiB), game id %.6s \"%.32s\"", path, mp5_dimg_format_name(mp5_dimg_format(s_img)), (unsigned) s_nent,
                        (unsigned) fst_sz, (unsigned) fst_off, (unsigned long long) (mp5_dimg_disc_size(s_img) >> 20), (unsigned long long) (s_file_size >> 20), (const char*) hdr, (const char*) hdr + 0x20);
    if (melee_cfg_int("MP5_DISC_THREAD", 1)) {   /* disc thread for all image formats so async reads never block the game thread */
        const uint32_t bsz = mp5_dimg_block_size(s_img);
        Mp5DWConfig c;
        memset(&c, 0, sizeof c);
        mp5_dahead_init(dw_ahead_read, NULL);
        mp5_disc_cache_hold_prio(mp5_dw_low_hold);
        c.read = dw_read; c.serve = mp5_dahead_serve; c.idle = mp5_dahead_step; c.prefetch = (bsz && melee_cfg_int("MP5_DISC_READAHEAD", 1)) ? dw_prefetch : NULL; c.ask_ui = ui_ask_game_thread; c.progress = mp5_watchdog_note_progress;
        s_dw = mp5_dw_start(&c);
        if (s_dw && port_load_plan_sink) {
            mp5_dahead_unpacker((Mp5DAheadUnpack) port_load_unpack);
            port_load_plan_sink(iso_plan_set, (PortLoadTake) mp5_dahead_take);
        }
        melee_vita_log_boot("[iso] disc thread %s (%u KiB blocks)", s_dw ? "started" : "NOT started: reading on the game thread", (unsigned) (bsz >> 10));
    }
    {
        /* 32 MiB whole-file cache (6 MiB max file; MP4's largest data file is 4 MiB), bounded to leave >= 24 MiB free in the newlib heap; dropped on
         * out-of-memory (vita_oom.cpp).  32 rather than 16: on the host read trace of a five-board session it halves what comes from the card
         * (reports/disc.md). */
        const int req_mb = melee_cfg_int("MP5_CACHE_MB", 32);
        const uint64_t budget = iso_clamp_cache_budget(req_mb);
        mp5_disc_cache_init(budget, 6u << 20);   /* MP5_CACHE_MB=0 switches the file cache off */
        s_disc_size = mp5_dimg_disc_size(s_img);
        s_ra_len = 0; s_ra_off = 0; s_ra_last_end = 0; s_ra_seq_bytes = 0; s_ra_entry = ~0u;
        if (!s_dw && mp5_disc_cache_enabled() && melee_cfg_int("MP5_DISC_READAHEAD", 1)) {
            s_ra_buf = (unsigned char*) malloc(RA_BUF_SIZE);
        }
        melee_vita_log_boot("[iso] file cache %u MiB (req %d MiB, max file 6 MiB), read-ahead %s",
                            (unsigned) (budget >> 20), req_mb, s_ra_buf ? "512 KiB" : (s_dw ? "worker" : "off"));
    }
    pend_mtx_ensure_init();
    reset_async_queue();
    { const int e = iso_lookup("sound/mpgcsnd.msm"); s_snd_ent = e > 0 ? (uint32_t) e : ~0u; }
    s_active = 1;
    host_dol_reader = iso_dol_read;
    if (mp5_disc_cache_enabled() && melee_cfg_int("MP5_CACHE_PRELOAD", 0)) mp5_disc_iso_preload_defaults();
    return 0;
fail:
    free(s_ra_buf); s_ra_buf = NULL; s_ra_len = 0; s_ra_seq_bytes = 0; s_disc_size = 0;
    mp5_dw_stop(s_dw); s_dw = NULL;
    reset_async_queue();
    mp5_dimg_close(s_img); s_img = NULL;
    if (s_fd >= 0) sceIoClose(s_fd);
    s_fd = -1; free(s_fst); s_fst = NULL;
    return -1;
}

/* sys/main.dol of the image (offset at 0x420 of the disc header): the boot-time loader of the disc-owned data blobs (port/runtime/nindata.c) reads from it */
static int iso_dol_read(unsigned off, void* dst, unsigned n)
{
    return s_active ? mp5_dol_read(pread_all, off, dst, n) : -1;
}

int mp5_disc_iso_active(void) { return s_active; }

/* closes the image again (tests; a future resume path): the DVD entry points go back to the runtime's own */
void mp5_disc_iso_close(void)
{
    if (!s_active && s_fd < 0) return;
    s_active = 0;
    host_dol_reader = NULL;
    free(s_ra_buf); s_ra_buf = NULL;
    s_ra_len = 0; s_ra_off = 0; s_ra_last_end = 0; s_ra_seq_bytes = 0; s_ra_entry = ~0u; s_disc_size = 0;
    mp5_dw_stop(s_dw); s_dw = NULL;
    mp5_disc_cache_shutdown();            /* after the disc thread: it writes into the cache's buffers */
    reset_async_queue();
    pend_mtx_destroy();
    mp5_dimg_close(s_img); s_img = NULL;
    if (s_fd >= 0) sceIoClose(s_fd);
    s_fd = -1; free(s_fst); s_fst = NULL; s_nent = 0; s_names = NULL;
}

/* ---- path -> entry ------------------------------------------------------------------------------------------------------------ */
static int find_child(uint32_t dir, const char* name, size_t n)
{
    uint32_t i = dir + 1, end = ent_b(dir);
    while (i < end && i < s_nent) {
        const char* nm = ent_name(i);
        if (strlen(nm) == n && !strncasecmp(nm, name, n)) return (int) i;
        i = ent_is_dir(i) ? ent_b(i) : i + 1;      /* skip a directory's subtree */
    }
    return -1;
}
static int iso_lookup(const char* path)
{
    uint32_t cur = 0;
    while (*path == '/') ++path;
    while (*path) {
        const char* e = strchr(path, '/');
        size_t n = e ? (size_t) (e - path) : strlen(path);
        int c;
        if (n == 0) { path = e ? e + 1 : path + n; continue; }
        if (!ent_is_dir(cur)) return -1;
        c = find_child(cur, path, n);
        if (c < 0) return -1;
        cur = (uint32_t) c;
        path += n;
        while (*path == '/') ++path;
    }
    return (int) cur;
}

/* ---- the DVD entry points ----------------------------------------------------------------------------------------------------- */
extern s32 __real_DVDConvertPathToEntrynum(char* path);
extern BOOL __real_DVDFastOpen(s32 entry, DVDFileInfo* fi);
extern BOOL __real_DVDOpen(char* path, DVDFileInfo* fi);
extern s32 __real_DVDReadPrio(DVDFileInfo* fi, void* addr, s32 len, s32 off, s32 prio);
extern BOOL __real_DVDReadAsyncPrio(DVDFileInfo* fi, void* addr, s32 len, s32 off, DVDCallback cb, s32 prio);
extern s32 __real_DVDGetDriveStatus(void);
extern s32 __real_DVDGetCommandBlockStatus(const DVDCommandBlock* b);
extern s32 __real_DVDCancel(DVDCommandBlock* b);
extern void __real_host_dvd_deliver(void);
extern void __real_DVDInit(void);

void __wrap_DVDInit(void)
{
    if (s_active) { host_log("DVDInit: disc image %s", s_iso_path); return; }
    __real_DVDInit();
}

s32 __wrap_DVDConvertPathToEntrynum(char* path)
{
    int e;
    if (!s_active) return __real_DVDConvertPathToEntrynum(path);
    e = iso_lookup(path);
    if (e < 0) host_log("DVDConvertPathToEntrynum: '%s' not found", path);
    return e;
}

BOOL __wrap_DVDFastOpen(s32 entry, DVDFileInfo* fi)
{
    if (!s_active) return __real_DVDFastOpen(entry, fi);
    if (entry < 1 || (uint32_t) entry >= s_nent || ent_is_dir((uint32_t) entry)) return FALSE;
    memset(fi, 0, sizeof *fi);
    fi->startAddr = (u32) (entry + 1);
    fi->length = ent_b((uint32_t) entry);
    fi->cb.state = DVD_STATE_END;
    return TRUE;
}

BOOL __wrap_DVDOpen(char* path, DVDFileInfo* fi)
{
    s32 e;
    if (!s_active) return __real_DVDOpen(path, fi);
    e = __wrap_DVDConvertPathToEntrynum(path);
    return e < 0 ? FALSE : __wrap_DVDFastOpen(e, fi);
}

static unsigned s_cached_reads;
static int cache_load(void* ctx, uint32_t entry, void* out, uint32_t len) { (void) ctx; return pread_retry(out, len, (uint64_t) ent_a(entry)); }

/* Reads a whole file into the pinned part of the file cache now (the first board / minigame files at start-up).  0 = pinned. */
int mp5_disc_iso_preload(const char* path)
{
    int e;
    if (!s_active || !mp5_disc_cache_enabled()) return -1;
    e = iso_lookup(path);
    if (e < 0 || ent_is_dir((uint32_t) e)) return -1;
    return mp5_disc_cache_pin((uint32_t) e, ent_b((uint32_t) e), cache_load, NULL);
}

/* Small files every mode reloads from scene to scene (title, menus, board, minigame instructions): pinned at start within half of MP5_CACHE_MB.
 * Off by default (MP5_CACHE_PRELOAD=1 to try): at 32 MiB the LRU keeps these anyway, and reading 4.4 MiB at start only makes the boot longer. */
static void mp5_disc_iso_preload_defaults(void)
{
    static const char* const k_files[] = {
        "data/gamemes.bin", "data/effect.bin", "data/win.bin", "data/mgconst.bin", "mess/board_e.dat", "mess/mini_e.dat", "mess/board_f.dat", "mess/mini_f.dat",
        "data/inst.bin", "data/bpause.bin", "data/board.bin"
    };
    unsigned i, ok = 0;
    for (i = 0; i < sizeof k_files / sizeof k_files[0]; ++i) if (mp5_disc_iso_preload(k_files[i]) == 0) ++ok;
    melee_vita_log_info("[iso] preloaded %u of %u files into the cache", ok, (unsigned) (sizeof k_files / sizeof k_files[0]));
}

/* Where does a read of a file land on the disc?  Returns the byte count to read (0 = nothing: past the end), -1 = not a file.  Fills the disc offset. */
static int iso_plan(DVDFileInfo* fi, s32 len, s32 off, uint32_t* ent_out, uint32_t* flen_out, uint64_t* disc_off)
{
    uint32_t e, flen;
    int64_t want = len;
    if (!fi || !fi->startAddr) return -1;
    e = fi->startAddr - 1u;
    if (e >= s_nent || ent_is_dir(e)) return -1;
    flen = ent_b(e);
    *ent_out = e; *flen_out = flen;
    if (off < 0 || (uint32_t) off >= flen) return 0;
    if ((int64_t) off + want > (int64_t) flen) want = (int64_t) flen - off;
    *disc_off = (uint64_t) ent_a(e) + (uint64_t) off;
    return (int) want;
}

/* the cache's name for this read: the file, or a piece of the sound bank.  0 = part of a file that is not kept */
static uint32_t iso_key(uint32_t e, uint32_t flen, uint32_t off, uint32_t want, uint32_t* klen, uint32_t* koff)
{
    if (e == s_snd_ent) {
        *klen = want; *koff = 0;
        return want >= SND_PIECE_MIN ? SND_KEY(off) : 0u;
    }
    *klen = flen; *koff = off;
    return e;
}

static int iso_read(DVDFileInfo* fi, void* addr, s32 len, s32 off)
{
    uint32_t e, flen, key, klen, koff;
    uint64_t doff = 0;
    const int want = iso_plan(fi, len, off, &e, &flen, &doff);
    if (want < 0 || (!addr && len > 0)) return -1;
    if (want == 0) { if (addr && len > 0) memset(addr, 0, (size_t) len); return 0; }
    key = iso_key(e, flen, (uint32_t) off, (uint32_t) want, &klen, &koff);
    if (key && mp5_disc_cache_lookup(key, koff, (uint32_t) want, addr)) { ++s_cached_reads; }
    else if (s_dw) {                      /* the disc thread keeps whole files as it reads them (mp5_dahead_serve) */
        if (disc_read_key(addr, (size_t) want, doff, key, klen) < 0) return -1;
    } else {
        if (ra_read(e, addr, (size_t) want, doff) < 0) return -1;
        mp5_disc_cache_miss(e, flen, (uint32_t) off, (uint32_t) want, addr);
    }
    if (want < len) memset((char*) addr + want, 0, (size_t) (len - want));
    ++s_reads; s_bytes += (unsigned long long) want;
    host_gx_notify_write(addr, (size_t) len);
    return want;
}

s32 __wrap_DVDReadPrio(DVDFileInfo* fi, void* addr, s32 len, s32 off, s32 prio)
{
    if (!s_active) return __real_DVDReadPrio(fi, addr, len, off, prio);
    return iso_read(fi, addr, len, off) < 0 ? -1 : len;
}

/* Asynchronous reads.  The completion callback runs from the retrace (host_dvd_deliver), in the order the reads were posted, as on the real drive.
 * With the disc thread the bytes are fetched meanwhile; a read the file cache can answer is copied at once, as before. */
typedef struct { DVDFileInfo* fi; DVDCallback cb; s32 len; s32 off; void* addr; s32 result; uint32_t ent, flen; int want; int threaded; Mp5DWReq rq; } Pending;
#define MAXP 256
static Pending s_pend[MAXP];
static unsigned s_ph, s_pt;      /* ring: head = next to deliver, tail = next free */
static _Alignas(8) SceKernelLwMutexWork s_pend_mtx;
static int s_pend_mtx_state;     /* 0 = uninit, 1 = initializing, 2 = ready */

static void pend_mtx_ensure_init(void)
{
    int st = __atomic_load_n(&s_pend_mtx_state, __ATOMIC_ACQUIRE);
    int zero = 0;
    if (st == 2) return;
    if (st == 0 && __atomic_compare_exchange_n(&s_pend_mtx_state, &zero, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (sceKernelCreateLwMutex(&s_pend_mtx, "mp5_iso_pend", 0, 0, NULL) >= 0) {
            __atomic_store_n(&s_pend_mtx_state, 2, __ATOMIC_RELEASE);
        } else {
            __atomic_store_n(&s_pend_mtx_state, 0, __ATOMIC_RELEASE);
        }
        return;
    }
    while (__atomic_load_n(&s_pend_mtx_state, __ATOMIC_ACQUIRE) == 1) {
        sceKernelDelayThread(100u);
    }
}

static void pend_mtx_lock(void)
{
    pend_mtx_ensure_init();
    if (__atomic_load_n(&s_pend_mtx_state, __ATOMIC_ACQUIRE) == 2) {
        sceKernelLockLwMutex(&s_pend_mtx, 1, NULL);
    }
}

static void pend_mtx_unlock(void)
{
    if (__atomic_load_n(&s_pend_mtx_state, __ATOMIC_ACQUIRE) == 2) {
        sceKernelUnlockLwMutex(&s_pend_mtx, 1);
    }
}

static void pend_mtx_destroy(void)
{
    int two = 2;
    if (__atomic_compare_exchange_n(&s_pend_mtx_state, &two, 0, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        sceKernelDeleteLwMutex(&s_pend_mtx);
    }
}

static void reset_async_queue(void)
{
    const int locked = (__atomic_load_n(&s_pend_mtx_state, __ATOMIC_ACQUIRE) == 2);
    if (locked) sceKernelLockLwMutex(&s_pend_mtx, 1, NULL);
    s_ph = s_pt = 0;
    memset(s_pend, 0, sizeof s_pend);
    if (locked) sceKernelUnlockLwMutex(&s_pend_mtx, 1);
}

BOOL __wrap_DVDReadAsyncPrio(DVDFileInfo* fi, void* addr, s32 len, s32 off, DVDCallback cb, s32 prio)
{
    Pending* p;
    uint64_t doff = 0;
    uint32_t key = 0, klen = 0, koff = 0;
    if (!s_active) return __real_DVDReadAsyncPrio(fi, addr, len, off, cb, prio);
    pend_mtx_lock();
    if (s_pt - s_ph >= MAXP) {
        pend_mtx_unlock();
        host_log("DVD async queue full");
        return FALSE;
    }
    p = &s_pend[s_pt % MAXP];
    memset(p, 0, sizeof *p);
    p->fi = fi; p->cb = cb; p->len = len; p->off = off; p->addr = addr;
    p->want = iso_plan(fi, len, off, &p->ent, &p->flen, &doff);
    if (p->want < 0 || (!addr && len > 0)) p->result = -1;
    else if (p->want == 0) { if (addr && len > 0) memset(addr, 0, (size_t) len); p->result = len; }
    else if (key = iso_key(p->ent, p->flen, (uint32_t) off, (uint32_t) p->want, &klen, &koff), key && (!s_dw || (uint32_t) p->want <= SYNC_COPY_MAX)
             && mp5_disc_cache_lookup(key, koff, (uint32_t) p->want, addr)) {
        ++s_cached_reads; ++s_reads; s_bytes += (unsigned long long) p->want;
        if (p->want < len) memset((char*) addr + p->want, 0, (size_t) (len - p->want));
        host_gx_notify_write(addr, (size_t) len);
        p->result = len;
    } else if (s_dw) {
        p->threaded = 1;
        p->rq.out = addr; p->rq.n = (size_t) p->want; p->rq.off = doff;
        p->rq.key = key; p->rq.key_len = klen;
        p->result = len;
        mp5_dw_post(s_dw, &p->rq);
    } else {
        if (ra_read(p->ent, addr, (size_t) p->want, doff) < 0) p->result = -1;
        else {
            mp5_disc_cache_miss(p->ent, p->flen, (uint32_t) off, (uint32_t) p->want, addr);
            if (p->want < len) memset((char*) addr + p->want, 0, (size_t) (len - p->want));
            ++s_reads; s_bytes += (unsigned long long) p->want;
            host_gx_notify_write(addr, (size_t) len);
            p->result = len;
        }
    }
    __atomic_store_n(&fi->cb.state, DVD_STATE_BUSY, __ATOMIC_RELEASE);
    ++s_pt;
    pend_mtx_unlock();
    return TRUE;
}

extern int host_dvd_deliver_mode(void) __attribute__((weak));

/* load_plan.c: what the next scenes will read, most urgent first (game thread) */
static void iso_plan_set(const PortLoadItem* it, int n, int pause_ms)
{
    Mp5DAheadItem a[MP5_DAHEAD_MAX];
    uint64_t sum = 0;
    unsigned k = 0;
    int i;
    Mp5DiscCacheStats c;
    const int unpack = melee_cfg_int("MP5_DISC_UNPACK", 1);
    if (!s_active || !s_dw || !mp5_disc_cache_enabled() || !melee_cfg_int("MP5_DISC_AHEAD", 1)) return;
    mp5_disc_cache_stats(&c);
    for (i = 0; i < n && k < MP5_DAHEAD_MAX; ++i) {
        Mp5DAheadItem* q = &a[k];
        q->src = 0;
        if (it[i].kind == PORT_LOAD_UNPACK) {
            const int e = iso_lookup(it[i].path);
            if (e <= 0 || !unpack) continue;
            q->src = (uint32_t) e; q->key = MP5_UNPACKED(it[i].dir, it[i].off); q->len = it[i].len; q->off = 0; ++k;
            continue;
        }
        if (it[i].kind == PORT_LOAD_FILE) {
            const int e = iso_lookup(it[i].path);
            if (e <= 0 || ent_is_dir((uint32_t) e)) continue;
            q->key = (uint32_t) e; q->len = ent_b((uint32_t) e); q->off = ent_a((uint32_t) e);
        } else {
            if (s_snd_ent == ~0u || it[i].len < SND_PIECE_MIN || it[i].len > ent_b(s_snd_ent) || it[i].off > ent_b(s_snd_ent) - it[i].len) continue;
            q->key = SND_KEY(it[i].off); q->len = it[i].len; q->off = (uint64_t) ent_a(s_snd_ent) + it[i].off;
        }
        if (sum + q->len > c.budget - c.budget / 8u) continue;      /* a list larger than the cache would only push itself out */
        sum += q->len; ++k;
    }
    mp5_dahead_set(a, k, pause_ms);
    mp5_dw_kick(s_dw);
}

void __wrap_host_dvd_deliver(void)
{
    __real_host_dvd_deliver();             /* (the folder reader's own queue: empty in ISO mode) */
    if (!s_active) return;
    const int mode = host_dvd_deliver_mode ? host_dvd_deliver_mode() : 1;   /* dvd_host.c: 0 = audio thread, 2 = network party (wait) */
    if (!mode) return;
    if (s_dw && port_load_plan) port_load_plan();   /* looks once a retrace whether the next scenes changed; the list comes back through port_load_plan_set */
    if (s_dw) mp5_dw_pump(s_dw);           /* a "Try again" question from the disc thread is asked here, on the game thread */
    const unsigned end = s_pt;
    for (;;) {
        Pending p;
        int rq_result = 0;
        uint64_t rq_off = 0;
        int canceled = 0;

        pend_mtx_lock();
        if (s_ph == s_pt || (mode == 2 && (int) (s_ph - end) >= 0)) {
            pend_mtx_unlock();
            break;
        }
        {
            Pending* q = &s_pend[s_ph % MAXP];
            if (q->threaded && !mp5_dw_done(&q->rq)) {
                if (mode != 2) {
                    pend_mtx_unlock();
                    break;   /* in order: a later read waits for this one */
                }
                (void) mp5_dw_wait(s_dw, &q->rq);
            }
            p = *q;
            if (p.threaded) {
                rq_result = q->rq.result;
                rq_off = q->rq.off;
            }
        }
        canceled = (p.fi && __atomic_load_n(&p.fi->cb.state, __ATOMIC_ACQUIRE) == DVD_STATE_CANCELED);
        if (p.threaded && !canceled && rq_result >= 0) {
            if (p.want < p.len) memset((char*) p.addr + p.want, 0, (size_t) (p.len - p.want));
            ++s_reads; s_bytes += (unsigned long long) p.want;
            host_gx_notify_write(p.addr, (size_t) p.len);
        }
        ++s_ph;                                   /* popped before unlock/callback: it may post the next read */
        if (!canceled && p.fi && !(p.threaded && rq_result < 0)) {
            __atomic_store_n(&p.fi->cb.state, DVD_STATE_END, __ATOMIC_RELEASE);
        }
        pend_mtx_unlock();

        if (p.threaded && !canceled && rq_result < 0) disc_fail(rq_result, rq_off);   /* (does not return) */
        if (canceled) {
            if (p.cb) p.cb(DVD_RESULT_CANCELED, p.fi);
        } else {
            if (p.cb) p.cb(p.result, p.fi);
        }
    }
}

s32 __wrap_DVDGetDriveStatus(void)
{
    if (!s_active) return __real_DVDGetDriveStatus();
    __wrap_host_dvd_deliver();
    return DVD_STATE_END;
}

s32 __wrap_DVDGetCommandBlockStatus(const DVDCommandBlock* b)
{
    s32 state;
    if (!s_active) return __real_DVDGetCommandBlockStatus(b);
    __wrap_host_dvd_deliver();             /* polled in spin loops: no interrupts here */
    if (!b) return DVD_STATE_END;
    pend_mtx_lock();
    state = __atomic_load_n(&b->state, __ATOMIC_ACQUIRE);
    pend_mtx_unlock();
    return state;
}

s32 __wrap_DVDCancel(DVDCommandBlock* b)
{
    if (!s_active) return __real_DVDCancel(b);
    pend_mtx_lock();
    if (b) __atomic_store_n(&b->state, DVD_STATE_CANCELED, __ATOMIC_RELEASE);
    if (s_dw && b) {
        unsigned target = s_pt;
        for (unsigned i = s_ph; i != s_pt; ++i) {
            if (s_pend[i % MAXP].fi && &s_pend[i % MAXP].fi->cb == b) { target = i; break; }
        }
        if (target != s_pt) {
            for (unsigned i = s_ph; i != target + 1u; ++i) {
                Pending* q = &s_pend[i % MAXP];
                if (q->threaded && !mp5_dw_done(&q->rq)) (void) mp5_dw_wait(s_dw, &q->rq);
            }
        }
    }
    pend_mtx_unlock();
    __wrap_host_dvd_deliver();
    return 0;
}

void mp5_disc_iso_log_stats(void)
{
    if (s_active) {
        Mp5DiscCacheStats c;
        mp5_disc_cache_stats(&c);
        melee_vita_log_info("[iso] cache: %u hits / %u misses (%llu KiB served, %llu KiB from the card), %u files %llu KiB of %llu KiB, %u pinned, %u evictions",
                            c.hits, c.misses, (unsigned long long) (c.hit_bytes >> 10), (unsigned long long) (c.miss_bytes >> 10), c.files, (unsigned long long) (c.used >> 10),
                            (unsigned long long) (c.budget >> 10), c.pinned, c.evictions);
    }
    if (s_active) melee_vita_log_info("[iso] %u reads, %llu KiB so far; %u retries, %u recovered, %u error screens", s_reads, s_bytes >> 10, s_retry.retries, s_retry.recovered, s_retry.screens);
    if (s_active && s_dw) {
        Mp5DAheadStats a;
        mp5_dahead_stats(&a);
        melee_vita_log_info("[iso] read-ahead: %u lists, %u files (%llu KiB) in %u steps, %u reads of the game found their file begun (%llu KiB), %u failed; unpacked ahead %u (%llu KiB), taken %u (%llu KiB)", a.lists, a.files,
                            (unsigned long long) (a.bytes >> 10), a.steps, a.adopted, (unsigned long long) (a.adopted_bytes >> 10), a.failed,
                            a.unpacked, (unsigned long long) (a.unpacked_bytes >> 10), a.taken, (unsigned long long) (a.taken_bytes >> 10));
    }
    if (s_active && s_img && mp5_dimg_block_size(s_img)) {
        Mp5DImgStats d;
        mp5_dimg_stats(s_img, &d);
        melee_vita_log_info("[iso] %s blocks: %u loaded, %u cache hits, %llu MiB from the card, %llu MiB decoded in %llu ms", mp5_dimg_format_name(mp5_dimg_format(s_img)), d.block_loads, d.block_hits,
                            (unsigned long long) (d.file_bytes >> 20), (unsigned long long) (d.decoded_bytes >> 20), (unsigned long long) (d.decode_us / 1000u));
    }
}

/* A whole file of the image into a malloc'd buffer (the caller may keep it: the boot UI's banner).  0 = ok. */
int mp5_disc_iso_read_file(const char* path, unsigned char** out, unsigned* size)
{
    int e;
    uint32_t len;
    unsigned char* b;
    if (!s_active) return -1;
    e = iso_lookup(path);
    if (e < 0 || ent_is_dir((uint32_t) e)) return -1;
    len = ent_b((uint32_t) e);
    if (len == 0 || len > (4u << 20)) return -1;
    b = (unsigned char*) malloc(len);
    if (!b) return -1;
    if (pread_all(b, len, ent_a((uint32_t) e)) < 0) { free(b); return -1; }
    *out = b; *size = len;
    return 0;
}
