/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Settings language (`lang`, en | fr, persistent in ux0:data/mp4/config.ini): the game text.  French needs the European disc (GMPP01): the
 * French message files and font are read from that disc (see vita_lang_core.h).  Without it the choice falls back to English. */
#include "vita_lang.h"
#include "vita_lang_core.h"
#include "vita_options.h"
#include "vita_log.h"
#include <stdio.h>
#include <string.h>

static int s_lang = MP5_LANG_ENGLISH;

/* the disc in use: the 6-character ID in its boot.bin (sys/ folder layout); "GMPP01" is the European disc */
static unsigned disc_mask(void)
{
    const char* dir = melee_cfg_get("disc_root");
    char p[300], id[7] = { 0 };
    FILE* f;
    if (!dir || !*dir) return MP5_LANG_DISC_MASK;
    snprintf(p, sizeof p, "%s/sys/boot.bin", dir);
    f = fopen(p, "rb");
    if (!f) return MP5_LANG_DISC_MASK;
    if (fread(id, 1, 6, f) != 6) id[0] = 0;
    fclose(f);
    return strcmp(id, "GMPP01") == 0 ? MP5_LANG_DISC_MASK_EUR : MP5_LANG_DISC_MASK;
}

int mp5_lang_init(void)
{
    static const char* const codes[2] = { "en", "fr" };
    unsigned avail = disc_mask();
    s_lang = mp5_lang_parse(melee_cfg_get("lang"), 0, avail);
    melee_cfg_set("lang_active", codes[s_lang == MP5_LANG_FRANCE ? 1 : 0]);
    melee_vita_log_boot("language: lang=%s -> %s (French %s on this disc)", melee_cfg_get("lang") ? melee_cfg_get("lang") : "en",
                        s_lang == MP5_LANG_FRANCE ? "fr" : "en", (avail >> MP5_LANG_FRANCE & 1u) ? "available" : "not available: needs GMPP01");
    return s_lang;
}
int mp5_lang_current(void) { return s_lang; }
