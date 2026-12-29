/* SPDX-License-Identifier: GPL-3.0-or-later */
/* config.txt reader: the key=value store of Melee HD's options.c (melee_cfg_*), without the HD settings page. */
#include "vita_options.h"
#include "vita_paths.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32   /* host test builds (MinGW has no setenv); the Vita uses setenv below */
#define setenv(k, v, o) _putenv_s((k), (v))
#endif

#define CFG_MAX 96
static struct { char key[48]; char val[96]; } s_cfg[CFG_MAX];
static int s_cfg_count;

void melee_cfg_set(const char* key, const char* value)
{
    for (int i = 0; i < s_cfg_count; ++i)
        if (!strcmp(s_cfg[i].key, key)) { snprintf(s_cfg[i].val, sizeof(s_cfg[i].val), "%s", value); return; }
    if (s_cfg_count >= CFG_MAX) return;
    snprintf(s_cfg[s_cfg_count].key, sizeof(s_cfg[0].key), "%s", key);
    snprintf(s_cfg[s_cfg_count].val, sizeof(s_cfg[0].val), "%s", value);
    ++s_cfg_count;
}
const char* melee_cfg_get(const char* key)
{
    for (int i = 0; i < s_cfg_count; ++i)
        if (!strcmp(s_cfg[i].key, key)) return s_cfg[i].val;
    const char* e = getenv(key);
    return e && *e ? e : NULL;
}
int melee_cfg_int(const char* key, int fallback)
{
    const char* v = melee_cfg_get(key);
    if (!v || !*v) return fallback;
    char* end = NULL;
    long n = strtol(v, &end, 10);
    return end && end != v && !*end ? (int) n : fallback;
}
#ifdef MELEE_VITA_RELEASE
/* Release builds (MP5_PLAYER=1) read only these keys from config.txt (Melee HD options.c release_cfg_allowed): test switches such as
 * MP5_AUTOEXIT_FRAMES, MP5_BOOT_SCENE, MP5_TEST_* or GXV_* debug keys are ignored, whatever config.txt says. Keep the list in step with
 * port/vita/RELEASE.md. */
int mp5_cfg_release_allowed(const char* key)
{
    static const char* const k_allow[] = {
        "disc_root", "disc_iso", "core3",
        "MP5_ARM_MHZ", "MP5_SAFE_START", "MP5_REQUIRE_OC",
        "MP5_BOOT_SLOW_S", "MP5_BOOT_STUCK_S", "MP5_KEEP_AWAKE", "MP5_ART_SOURCE", "lang",
    };
    for (size_t i = 0; i < sizeof k_allow / sizeof k_allow[0]; ++i)
        if (!strcmp(key, k_allow[i])) return 1;
    return 0;
}
#else
int mp5_cfg_release_allowed(const char* key) { (void) key; return 1; }
#endif
#ifndef MP5_CONFIG_PATH
#define MP5_CONFIG_PATH MELEE_HD_CONFIG_TXT
#endif
void mp5_config_load(void)
{
    FILE* f = fopen(MP5_CONFIG_PATH, "r");
    char line[256];
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char* nl = strpbrk(line, "\r\n");
        char* eq;
        if (nl) *nl = 0;
        if (line[0] == '#' || line[0] == '\0') continue;
        eq = strchr(line, '=');
        if (!eq || eq == line) continue;
        *eq = 0;
        if (!mp5_cfg_release_allowed(line)) continue;
        melee_cfg_set(line, eq + 1);
        /* the console has no environment: MELEE_* / MP5_* are the game's own getenv switches, GXV_* the renderer's */
        if (!strncmp(line, "MELEE_", 6) || !strncmp(line, "MP5_", 4) || !strncmp(line, "GXV_", 4)) setenv(line, eq + 1, 1);
    }
    fclose(f);
}
