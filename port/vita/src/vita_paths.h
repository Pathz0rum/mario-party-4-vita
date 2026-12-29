/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Where the Mario Party 4 Vita port keeps its files (adapted from Melee HD's vita_paths.h). */
#ifndef MP5_VITA_PATHS_H
#define MP5_VITA_PATHS_H

#include "../../include/port/game_id.h"

#ifndef MELEE_HD_ROOT
#define MELEE_HD_ROOT GAME_DATA_ROOT
#endif

/* The player's own GMPE01 (USA) or GMPP01 (EUR) disc, in one of two layouts:
 *   dump file   any name, found by what is inside it (vita_disc_find.c: ISO / GCM / NKit / CISO / GCZ / WIA / RVZ in ux0:data/mp4, ux0:data, ux0:download, uma0:/imc0:data/mp4)
 *   extracted   ux0:data/mp4/game/{sys,files}/...  (Dolphin "Extract Entire Disc"), or ux0:data/mp4/{sys,files}/... directly
 * PS TV / USB storage (uma0:, imc0:) is searched the same way. */
#define MP5_DISC_ISO             MELEE_HD_ROOT "/" GAME_DISC_ID ".iso"   /* (the old fixed name; any name works now) */
#define MP5_DISC_DIR_GAME        MELEE_HD_ROOT "/game"
#define MP5_DISC_DIR_ROOT        MELEE_HD_ROOT
#define MP5_DISC_DIR_UMA0        "uma0:data/" GAME_DIR "/game"
#define MP5_DISC_DIR_IMC0        "imc0:data/" GAME_DIR "/game"
#define MELEE_HD_SAVE_DIR        MELEE_HD_ROOT "/save"
#define MELEE_HD_CONFIG_TXT      MELEE_HD_ROOT "/config.txt"  /* tester switches, key=value per line */
#define MELEE_HD_LOG             MELEE_HD_ROOT "/log.txt"
#define MELEE_HD_LOG_PREV        MELEE_HD_ROOT "/log.txt.prev"
#define MP5_HDTEX_DIR            MELEE_HD_ROOT "/hdtex"       /* HD texture pack (Dolphin format, GMPE01 names) */
#define MP5_HDTEX_CACHE_DIR      MELEE_HD_ROOT "/hdtexcache"  /* converted textures (DXT, written by the pack converter) */
#define MP5_SHADERCACHE_DIR      MELEE_HD_ROOT "/shadercache"

#endif
