/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Retry policy for reads from the disc image (SD card / USB), header-only and free of Vita calls so the host test drives the very code the console runs.
 * Rule (Melee HD's disc.c, adapted): a failed read is repeated MP5_DISC_RETRIES times with a growing pause (0, 40, 120, 300, 700, 1500, then 3000 ms: under 9 s
 * in all, so the player is not left looking at a loading picture; the descriptor is re-opened before each retry:
 * a stale handle after sleep or a card hiccup); if it still fails the "Try again / Exit" screen is raised ONCE per round, Try again starts another round.
 * Without a person (a test run, or no screen up any more) the screen answers by itself and the policy gives up after MP5_DISC_QUICK_GIVEUP instant answers. */
#ifndef MP5_VITA_DISC_RETRY_H
#define MP5_VITA_DISC_RETRY_H

#include <stddef.h>
#include <stdint.h>

#define MP5_DISC_RETRIES 8u
#define MP5_DISC_QUICK_GIVEUP 3u      /* "Try again" answers in under 200 ms in a row: nobody is looking at the screen */

typedef struct Mp5DiscRetryOps {
    void* ctx;
    int (*read)(void* ctx, void* out, size_t n, uint64_t off);   /* > 0 bytes read (may be short), 0 end of file, < 0 error */
    void (*reopen)(void* ctx);                                   /* close and open the image again (may be NULL) */
    void (*sleep_ms)(unsigned ms);
    unsigned (*now_ms)(void);
    int (*ask)(void* ctx, const char* detail);                   /* the Try again / Exit screen: 1 = try again, 0 = exit */
    void (*log)(const char* line);                               /* may be NULL */
} Mp5DiscRetryOps;

typedef struct Mp5DiscRetryStats { unsigned reads, retries, recovered, screens, gave_up; } Mp5DiscRetryStats;

/* Reads exactly n bytes at off.  0 = ok, -1 = failed for good (the player chose Exit, or nobody answered), -2 = end of file (a short image: no retry). */
static inline int mp5_disc_retry_read(const Mp5DiscRetryOps* o, Mp5DiscRetryStats* st, void* out, size_t n, uint64_t off)
{
    static const unsigned k_backoff_ms[] = { 0u, 40u, 120u, 300u, 700u, 1500u, 3000u };
    const unsigned n_backoff = (unsigned) (sizeof(k_backoff_ms) / sizeof(k_backoff_ms[0]));
    unsigned char* p = (unsigned char*) out;
    unsigned quick = 0;
    while (n) {
        unsigned attempt = 0;
        int r;
        for (;;) {
            r = o->read(o->ctx, p, n, off);
            if (r > 0) { if (attempt) { ++st->recovered; if (o->log) o->log("[iso] read recovered after retries"); } break; }
            if (r == 0 && attempt >= 2u) return -2;
            if (attempt >= MP5_DISC_RETRIES) {
                const unsigned t0 = o->now_ms();
                int again;
                if (r == 0) return -2;
                ++st->screens;
                if (o->log) o->log("[iso] read failed after all retries: asking the player");
                again = o->ask(o->ctx, "disc image: read error (card or drive not answering)");
                if (again <= 0) { ++st->gave_up; return -1; }
                if (o->now_ms() - t0 < 200u) { if (++quick >= MP5_DISC_QUICK_GIVEUP) { ++st->gave_up; return -1; } } else quick = 0;
                attempt = 0;
                continue;
            }
            {
                const unsigned ms = k_backoff_ms[attempt < n_backoff ? attempt : n_backoff - 1u];
                if (ms) o->sleep_ms(ms);
            }
            if (o->reopen) o->reopen(o->ctx);
            ++attempt; ++st->retries;
        }
        ++st->reads;
        p += r; off += (uint64_t) r; n -= (size_t) r;
    }
    return 0;
}

#endif
