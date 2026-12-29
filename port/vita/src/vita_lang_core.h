/* SPDX-License-Identifier: GPL-3.0-or-later */
/* System language -> the port's language choice, hardware free (P11).  vita_lang.c feeds it from sceAppUtilSystemParamGetInt(LANG);
 * the host test (port/tests/lang_test.c) feeds it by hand.
 *
 * What the USA disc (GMPE01) really holds (checked in the extracted disc, files/mess/ and window.c:194-200):
 *   messdata.bin (112,396 bytes, Shift-JIS text; used when GWLanguageGet() == HUWIN_LANG_JAPAN) and messdata_eng.bin (144,036 bytes, English; every other
 *   language number loads this one), board.dat (shared).  So the disc carries Japanese and English message files and nothing else: German / French / Italian /
 *   Spanish exist as language numbers (HUWIN_LANG_*, gamework.h:48-53) and as code branches (gamemes.c record / winner banners) but have no message data.
 *   The Japanese file is NOT offered here: the disc has a single window font (data/win.bin) and the Japanese path switches to a different glyph-width table and a
 *   408-row font layout (window.c:266, 637) that nothing in this port has exercised.  Until a Japanese run is looked at, every system language picks English.
 */
#ifndef MP5_VITA_LANG_CORE_H
#define MP5_VITA_LANG_CORE_H
#ifdef __cplusplus
extern "C" {
#endif

/* the game's own language numbers (include/game/gamework.h) */
enum { MP5_LANG_JAPAN = 0, MP5_LANG_ENGLISH = 1, MP5_LANG_GERMANY = 2, MP5_LANG_FRANCE = 3, MP5_LANG_ITALY = 4, MP5_LANG_SPAIN = 5 };

/* languages whose message data is on the disc AND are cleared for use (bit n = MP5_LANG_n).  French is cleared when the EUR disc (GMPP01) is the one in use:
 * its mess/ *_f.dat files are the French overlay (the caller passes the mask that matches the disc it found). */
#define MP5_LANG_DISC_MASK      (1u << MP5_LANG_ENGLISH)
#define MP5_LANG_DISC_MASK_EUR  ((1u << MP5_LANG_ENGLISH) | (1u << MP5_LANG_FRANCE))
/* languages that have message data on the disc at all (documentation / the host test; Japanese is present but not cleared) */
#define MP5_LANG_ON_DISC    ((1u << MP5_LANG_ENGLISH) | (1u << MP5_LANG_JAPAN))

/* SceSystemParamLang values (psp2/system_param.h), copied so the test needs no SDK */
enum { MP5_SYS_JAPANESE = 0, MP5_SYS_ENGLISH_US = 1, MP5_SYS_FRENCH = 2, MP5_SYS_SPANISH = 3, MP5_SYS_GERMAN = 4, MP5_SYS_ITALIAN = 5, MP5_SYS_ENGLISH_GB = 18 };

/* the game language the system language asks for, or -1 when the game has no such language */
static inline int mp5_lang_wanted(int sys)
{
    switch (sys) {
        case MP5_SYS_JAPANESE: return MP5_LANG_JAPAN;
        case MP5_SYS_ENGLISH_US: case MP5_SYS_ENGLISH_GB: return MP5_LANG_ENGLISH;
        case MP5_SYS_GERMAN: return MP5_LANG_GERMANY;
        case MP5_SYS_FRENCH: return MP5_LANG_FRANCE;
        case MP5_SYS_ITALIAN: return MP5_LANG_ITALY;
        case MP5_SYS_SPANISH: return MP5_LANG_SPAIN;
        default: return -1;
    }
}
/* the language to use: the wanted one when available in `avail`, else English */
static inline int mp5_lang_pick(int sys, unsigned avail)
{
    int w = mp5_lang_wanted(sys);
    return (w >= 0 && (avail >> w & 1u)) ? w : MP5_LANG_ENGLISH;
}
/* the player's Settings value of `lang` (en | fr): fr only when French is available on the disc in use; anything else, or empty, is English */
static inline int mp5_lang_parse(const char* v, int sys, unsigned avail)
{
    (void) sys;
    if (v && v[0] == 'f' && v[1] == 'r' && !v[2] && (avail >> MP5_LANG_FRANCE & 1u)) return MP5_LANG_FRANCE;
    return MP5_LANG_ENGLISH;
}
#ifdef __cplusplus
}
#endif
#endif
