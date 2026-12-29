/* SPDX-License-Identifier: GPL-3.0-or-later */
/* P11 host test: system language -> game language, the string table, and vita_lang.c's config handling (the sce call is replaced by MP5_SYS_LANG on the host).
 * Build + run:  tests/lang_test.sh */
#include "vita_lang.h"
#include "vita_lang_core.h"
#include "vita_options.h"
#include "vita_disc_find.h"
#include "disc/mp5_dfind.h"
#include "ui/ui_strings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void melee_vita_log_boot(const char* f, ...) { (void) f; }

/* the disc finder: the test sets the game ID it "found" (the host has no card) */
static Mp5DFound s_disc;
const Mp5DFound* mp5_disc_find(void) { return &s_disc; }
static void set_disc(Mp5DFindResult res, const char* id) { s_disc.res = res; snprintf(s_disc.game_id, sizeof s_disc.game_id, "%s", id); }
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    int sys;
    /* the pure mapping */
    CHECK(mp5_lang_wanted(MP5_SYS_ENGLISH_US) == MP5_LANG_ENGLISH && mp5_lang_wanted(MP5_SYS_ENGLISH_GB) == MP5_LANG_ENGLISH);
    CHECK(mp5_lang_wanted(MP5_SYS_GERMAN) == MP5_LANG_GERMANY && mp5_lang_wanted(MP5_SYS_FRENCH) == MP5_LANG_FRANCE);
    CHECK(mp5_lang_wanted(MP5_SYS_ITALIAN) == MP5_LANG_ITALY && mp5_lang_wanted(MP5_SYS_SPANISH) == MP5_LANG_SPAIN);
    CHECK(mp5_lang_wanted(MP5_SYS_JAPANESE) == MP5_LANG_JAPAN && mp5_lang_wanted(11) == -1);   /* 11 = Korean */
    /* on this disc every system language ends in English */
    for (sys = 0; sys < 24; ++sys) CHECK(mp5_lang_pick(sys, MP5_LANG_DISC_MASK) == MP5_LANG_ENGLISH);
    /* a disc that did have German + Japanese would be followed */
    CHECK(mp5_lang_pick(MP5_SYS_GERMAN, MP5_LANG_DISC_MASK | 1u << MP5_LANG_GERMANY) == MP5_LANG_GERMANY);
    CHECK(mp5_lang_pick(MP5_SYS_JAPANESE, MP5_LANG_ON_DISC) == MP5_LANG_JAPAN);
    CHECK(mp5_lang_pick(MP5_SYS_FRENCH, MP5_LANG_ON_DISC) == MP5_LANG_ENGLISH);
    /* config values */
    /* Settings value `lang`: fr only when French is on the disc in use (GMPP01); English otherwise */
    CHECK(mp5_lang_parse(NULL, 0, MP5_LANG_DISC_MASK) == MP5_LANG_ENGLISH);
    CHECK(mp5_lang_parse("en", 0, MP5_LANG_DISC_MASK_EUR) == MP5_LANG_ENGLISH);
    CHECK(mp5_lang_parse("fr", 0, MP5_LANG_DISC_MASK_EUR) == MP5_LANG_FRANCE);
    CHECK(mp5_lang_parse("fr", 0, MP5_LANG_DISC_MASK) == MP5_LANG_ENGLISH);   /* USA disc: no French */
    CHECK(mp5_lang_parse("de", 0, MP5_LANG_DISC_MASK_EUR) == MP5_LANG_ENGLISH);
    CHECK(mp5_lang_parse("xx", 0, MP5_LANG_DISC_MASK_EUR) == MP5_LANG_ENGLISH);
    /* vita_lang.c through the config store: the disc finder's game ID (any dump format) names the disc */
    set_disc(MP5_FIND_NONE, "");
    melee_cfg_set("lang", "fr");
    CHECK(mp5_lang_init() == MP5_LANG_ENGLISH && !strcmp(melee_cfg_get("lang_active"), "en"));   /* no disc found: English */
    set_disc(MP5_FIND_OK, "GMPE01");
    CHECK(mp5_lang_init() == MP5_LANG_ENGLISH && !strcmp(melee_cfg_get("lang_active"), "en"));   /* USA disc: no French */
    set_disc(MP5_FIND_OK, "GMPP01");
    CHECK(mp5_lang_init() == MP5_LANG_FRANCE && !strcmp(melee_cfg_get("lang_active"), "fr") && mp5_lang_current() == MP5_LANG_FRANCE);   /* EUR disc: French */
    melee_cfg_set("lang", "en");
    CHECK(mp5_lang_init() == MP5_LANG_ENGLISH && !strcmp(melee_cfg_get("lang_active"), "en") && mp5_lang_current() == MP5_LANG_ENGLISH);
    /* string table: every id has text, none empty, no stray line breaks */
    for (sys = 0; sys < MP5_STR_COUNT; ++sys) { CHECK(mp5_str(sys)[0] != 0); CHECK(!strchr(mp5_str(sys), '\n')); }
    CHECK(mp5_str(MP5_STR_COUNT)[0] == 0 && mp5_str(-1)[0] == 0);
    CHECK(!strcmp(mp5_str(MP5_STR_BTN_EXIT), "Exit"));
    printf("lang_test: %s (%d strings)\n", fails ? "FAIL" : "OK", MP5_STR_COUNT);
    return fails != 0;
}
