/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "../include/port/test_env.h"
#include "../include/port/game_id.h"
#include "mp5_settings.h"
#include "../vita/src/ui/controls_layout.h"
#include "../vita/src/vita_safe_replace.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef MP5S_VERSION
#define MP5S_VERSION "1.0.0"
#endif

static const mp5s_desc kTable[MP5S_COUNT] = {
    [MP5S_LAYOUT]    = { "control_layout", "Control Layout", "Which buttons confirm and go back. Custom lets you choose them all.", 0, 0, 0, 3, { "standard", "nintendo", "custom" }, 0 },
    [MP5S_REAR]      = { "rear_touch", "Rear Touch", "The touch pad on the back works as Select, or as L and R.", 1, 0, 0, 3, { "off", "z", "lr" }, 0 },
    [MP5S_STICK]     = { "stick_sensitivity", "Stick Sensitivity", "How quickly the stick reaches full speed.", 0, 1, 5, 0, { 0 }, 0 },
    [MP5S_DEADZONE]  = { "deadzone", "Stick Dead Zone", "How far the stick moves before anything happens.", 0, 1, 3, 0, { 0 }, 0 },
    [MP5S_VIBRATION] = { "vibration", "Vibration", "Controllers on a PS TV shake during the game.", 0, 0, 0, 2, { "on", "off" }, 0 },
    [MP5S_DPAD]      = { "dpad_moves", "D-pad Moves", "The directional buttons move you too, like the stick.", 0, 0, 0, 2, { "on", "off" }, 0 },
    [MP5S_PADS]      = { "extra_pads", "Extra Controllers", "Who extra controllers play for. Auto finds it out.", 1, 0, 0, 3, { "auto", "mirror", "own" }, 0 },
    [MP5S_MUSIC]     = { "music_volume", "Music Volume", "How loud the music is.", 2, 1, 10, 0, { 0 }, 0 },
    [MP5S_SFX]       = { "sfx_volume", "Sound Effects Volume", "How loud sounds and voices are.", 2, 1, 10, 0, { 0 }, 0 },
    [MP5S_AUDIO_RATE] = { "audio_output", "Sound Output", "Original plays the sound just as the game makes it.", 2, 0, 0, 2, { "48k", "32k" }, 1 },
    [MP5S_TOUCH]     = { "touch_shortcuts", "Touch Screen", "Tap what you want to choose, or swipe to move. Top corners: left is Start, right goes back.", 1, 0, 0, 2, { "on", "off" }, 0 },
    [MP5S_ASPECT]    = { "aspect", "Aspect Ratio", "16:9 shows more at the sides. 4:3 is the original picture.", 3, 0, 0, 2, { "auto", "4_3" }, 0 },
    [MP5S_FPS]       = { "performance_overlay", "Frame Counter", "Shows how many pictures per second the game draws.", 1, 0, 0, 3, { "off", "fps", "detailed" }, 0 },
    [MP5S_SCREEN]    = { "screen_size", "4:3 Pictures", "Fit keeps their shape. Stretch fills the screen.", 3, 0, 0, 2, { "fit", "full" }, 1 },
    [MP5S_PERF]      = { "performance_mode", "Performance Mode", "Auto 60 keeps full speed in busy scenes. Steady slows the game down instead.", 4, 0, 0, 2, { "auto", "steady" }, 1 },
    [MP5S_CLOCKS]    = { "clock_profile", "Clock Speed", "500 MHz needs PSVshellPlus. Without it the game runs at 444 MHz.", 4, 0, 0, 3, { "fast", "standard", "system" }, 1 },
    [MP5S_CORE4]     = { "fourth_core", "Fourth Core", "Extra power for sound and movies. Needs CapUnlocker.", 4, 0, 0, 2, { "on", "off" }, 1 },
    [MP5S_BOOTCHECK] = { "speed_check", "Speed Tip at Start", "Tells you once if the game could run smoother.", 4, 0, 0, 2, { "on", "off" }, 0 },
    [MP5S_PING]      = { "ping_display", "Ping Display", "Shows the delay to the other players while you play together.", 1, 0, 0, 2, { "off", "on" }, 0 },
    [MP5S_CONNECTION] = { "connection", "Connection", "Auto is the fastest. Relay Only hides your address from the others.", MP5S_PAGE_ONLINE, 0, 0, 2, { "auto", "relay" }, 0 },
    [MP5S_DELAY]     = { "input_delay", "Input Delay", "Auto chooses for you. A longer delay is steadier but slower to react.", MP5S_PAGE_ONLINE, 0, 0, 5, { "auto", "1", "2", "3", "4" }, 0 },
    [MP5S_HUD]       = { "hud_position", "Scores and Icons", "Where scores and icons stand in the wide picture.", 3, 0, 0, 2, { "edges", "centred" }, 0 },
    [MP5S_MOVIES]    = { "movie_mode", "Movies", "Fill uses the whole screen. Fit shows the whole movie.", 3, 0, 0, 2, { "fill", "fit" }, 0 },
    [MP5S_ZOOM]      = { "zoom", "Screen Zoom", "Makes the whole picture larger or smaller.", 3, 0, 0, 6, { "100%", "105%", "110%", "115%", "120%", "95%" }, 0 },
    [MP5S_AA]        = { "anti_aliasing", "Smooth Edges", "Makes the edges of the picture smooth.", 5, 0, 0, 2, { "2x", "off" }, 1 },
    [MP5S_AUTOQ]     = { "autoq", "Adaptive Smoothing", "Smoothing rests while the picture is very busy.", 5, 0, 0, 2, { "on", "off" }, 0 },
    [MP5S_ART2D]     = { "sharp_text", "Sharp Text", "Text, scores and icons are drawn clearly.", 5, 0, 0, 2, { "on", "off" }, 0 },
    [MP5S_MIPS]      = { "calm_distance", "Steady Textures", "Floors and walls far away do not flicker.", 5, 0, 0, 2, { "on", "off" }, 1 },
    [MP5S_SHADOWS]   = { "clear_shadows", "Clear Shadows", "Shadows show the shape of whoever casts them.", 5, 0, 0, 2, { "on", "off" }, 0 },
    [MP5S_UNLOCK]    = { "unlock_everything", "Unlock Everything", "Opens every board, minigame and COM level. Your save stays as it is.", 6, 0, 0, 2, { "off", "on" }, 0 },
    [MP5S_TURNS]     = { "computer_turns", "Computer Turns", "Fast makes the turns of COM players on a board go by quicker.", 6, 0, 0, 2, { "normal", "fast" }, 0 },
    [MP5S_PARTY]     = { "party_setup", "Party Setup", "Last Used begins with the players, board and rules of your last party.", 6, 0, 0, 2, { "standard", "last" }, 0 },
    [MP5S_SHAKE]     = { "screen_shake", "Screen Shake", "Off keeps the picture still when something lands or blows up.", 6, 0, 0, 2, { "on", "off" }, 0 },
    [MP5S_LANGUAGE]  = { "lang", "Language", "The text of the game. Francais needs the European disc (GMPP01) and applies at the next start.", 6, 0, 0, 2, { "en", "fr" }, 1 },
};

/* Display names of the choices, same order as the file values */
static const char* const kLabel[MP5S_COUNT][6] = {
    [MP5S_LAYOUT] = { "Standard", "Nintendo-style", "Custom" },
    [MP5S_REAR] = { "Off", "As Select", "L and R" },
    [MP5S_VIBRATION] = { "On", "Off" },
    [MP5S_TOUCH] = { "On", "Off" },
    [MP5S_DPAD] = { "On", "Off" },
    [MP5S_PADS] = { "Auto", "Mirror P1", "Own Players" },
    [MP5S_ASPECT] = { "16:9", "4:3" },
    [MP5S_HUD] = { "At the sides", "In the middle" },
    [MP5S_MOVIES] = { "Fill", "Fit" },
    [MP5S_ZOOM] = { "100%", "105%", "110%", "115%", "120%", "95%" },
    [MP5S_FPS] = { "Off", "On", "Detailed" },
    [MP5S_SCREEN] = { "Fit", "Stretch" },
    [MP5S_AA] = { "On", "Off" },
    [MP5S_AUTOQ] = { "On", "Off" },
    [MP5S_ART2D] = { "On", "Off" },
    [MP5S_MIPS] = { "On", "Off" },
    [MP5S_SHADOWS] = { "On", "Off" },
    [MP5S_AUDIO_RATE] = { "Standard", "Original" },
    [MP5S_PERF] = { "Auto 60", "Steady" },
    [MP5S_CLOCKS] = { "500 MHz", "444 MHz", "System" },
    [MP5S_CORE4] = { "On", "Off" },
    [MP5S_BOOTCHECK] = { "On", "Off" },
    [MP5S_PING] = { "Off", "On" },
    [MP5S_CONNECTION] = { "Auto", "Relay Only" },
    [MP5S_DELAY] = { "Auto", "1 frame", "2 frames", "3 frames", "4 frames" },
    [MP5S_UNLOCK] = { "Off", "On" },
    [MP5S_TURNS] = { "Normal", "Fast" },
    [MP5S_PARTY] = { "Standard", "Last Used" },
    [MP5S_SHAKE] = { "On", "Off" },
    [MP5S_LANGUAGE] = { "English", "Francais" },
};
static const char* const kPageTitle[MP5S_PAGES] = { "Controls", "Vita", "Sound", "Picture", "Speed", "Graphics", "Game" };

static const char* const kBindKey[MP5_CUSTOM_BIND_COUNT] = {
    "bind_a", "bind_b", "bind_x", "bind_y", "bind_z", "bind_l", "bind_r", "bind_start"
};
static const char* const kBindAction[MP5_CUSTOM_BIND_COUNT] = {
    "Confirm / Jump", "Back / Cancel", "Erase", "Copy", "Map / Practice", "Left Shoulder", "Right Shoulder", "Pause"
};
static const int kBindDef[MP5_CUSTOM_BIND_COUNT] = {
    VS_CROSS, VS_CIRCLE, VS_SQUARE, VS_TRIANGLE, VS_SELECT, VS_L, VS_R, VS_START
};
static const struct { int vs; const char* key; } kVsrcKeys[] = {
    { VS_CROSS, "cross" },
    { VS_CIRCLE, "circle" },
    { VS_SQUARE, "square" },
    { VS_TRIANGLE, "triangle" },
    { VS_L, "l" },
    { VS_R, "r" },
    { VS_START, "start" },
    { VS_SELECT, "select" },
    { VS_REAR, "rear" },
};

static int s_val[MP5S_COUNT];
static int s_bind[MP5_CUSTOM_BIND_COUNT];
static int s_loaded;
static int s_dirty;
static int s_base[MP5S_COUNT];   /* values as last loaded / saved: what Discard goes back to */
static int s_bind_base[MP5_CUSTOM_BIND_COUNT];
static int s_run[MP5S_COUNT];    /* values this run started with: what the next-start rows are compared with */
static int s_run_set;
static char s_path[300];
static char s_party[MP5S_PARTY_MAX];  /* last_party: digits and commas (not a setting: defaults() leaves it) */
static char s_name[MP5S_NAME_MAX], s_name_base[MP5S_NAME_MAX];   /* player name (text; not a table row) */

const mp5s_desc* mp5s_info(int id) { return (id >= 0 && id < MP5S_COUNT) ? &kTable[id] : NULL; }
const char* mp5s_page_title(int page)
{
    if (page == MP5S_INFO_PAGE) return "About";
    if (page == MP5S_PAGE_ONLINE) return "Online Settings";
    return (page >= 0 && page < MP5S_PAGES) ? kPageTitle[page] : "";
}

int mp5s_page_rows(int page, int* ids)
{
    int i, n = 0;
    for (i = 0; i < MP5S_COUNT; i++)
        if (kTable[i].page == page && n < MP5S_ROWS_MAX) ids[n++] = i;
    return n;
}

static int clean_name(char* dst, const char* src)
{
    int n = 0;
    if (src) {
        while (*src == ' ') src++;
        for (; *src && n < MP5S_NAME_MAX - 1; src++) {
            unsigned char ch = (unsigned char) *src;
            if (ch < 32 || ch > 126 || ch == '=' || ch == '#' || ch == ';') continue;
            dst[n++] = (char) ch;
        }
    }
    while (n && dst[n - 1] == ' ') n--;
    dst[n] = 0;
    return n;
}

/* the numbers of the last party; anything else in the text makes it empty */
static void take_party(const char* s)
{
    size_t n = s ? strlen(s) : 0;
    if (n >= sizeof s_party || strspn(s ? s : "", "0123456789,") != n) n = 0;
    if (n) memcpy(s_party, s, n);
    s_party[n] = 0;
}

static const char* vsrc_to_key(int vs)
{
    unsigned i;
    for (i = 0; i < sizeof kVsrcKeys / sizeof kVsrcKeys[0]; i++)
        if (kVsrcKeys[i].vs == vs) return kVsrcKeys[i].key;
    return NULL;
}

static int key_to_vsrc(const char* s)
{
    unsigned i;
    for (i = 0; i < sizeof kVsrcKeys / sizeof kVsrcKeys[0]; i++)
        if (!strcmp(s, kVsrcKeys[i].key)) return kVsrcKeys[i].vs;
    return VS_NONE;
}

static void defaults(void)
{
    int i;
    s_name[0] = 0;
    for (i = 0; i < MP5S_COUNT; i++) s_val[i] = kTable[i].def;
    for (i = 0; i < MP5_CUSTOM_BIND_COUNT; i++) s_bind[i] = kBindDef[i];
}

void mp5s_set_path(const char* path)
{
    if (path) { strncpy(s_path, path, sizeof s_path - 1); s_path[sizeof s_path - 1] = 0; }
}

const char* mp5s_path(void)
{
    if (!s_path[0]) {
#ifdef __vita__
        const char* e = MP5_TEST_ENV("MP5_TEST_CONFIG"); /* a test run that presses about in the menus leaves the owner's settings alone */
        strncpy(s_path, (e && *e) ? e : GAME_DATA_ROOT "/config.ini", sizeof s_path - 1);
#else
        const char* e = getenv("MP5_CONFIG");
        strncpy(s_path, (e && *e) ? e : "mp4_config.ini", sizeof s_path - 1);
#endif
    }
    return s_path;
}

static int clamp_value(int id, int v)
{
    const mp5s_desc* d = &kTable[id];
    if (d->is_scale) return v < 1 ? 1 : v > 10 ? 10 : v;
    return (v < 0 || v >= d->nchoice) ? d->def : v;
}

static void parse_line(char* line)
{
    char *eq, *k, *v;
    int i, n;
    while (*line == ' ' || *line == '\t') line++;
    if (*line == '#' || *line == ';' || *line == '[' || !*line) return;
    eq = strchr(line, '=');
    if (!eq) return;
    *eq = 0;
    k = line; v = eq + 1;
    n = (int) strlen(k); while (n && (k[n - 1] == ' ' || k[n - 1] == '\t')) k[--n] = 0;
    while (*v == ' ' || *v == '\t') v++;
    n = (int) strlen(v); while (n && (v[n - 1] == ' ' || v[n - 1] == '\t' || v[n - 1] == '\r' || v[n - 1] == '\n')) v[--n] = 0;
    if (!strcmp(k, "player_name")) { clean_name(s_name, v); return; }
    if (!strcmp(k, "last_party")) { take_party(v); return; }
    for (i = 0; i < MP5_CUSTOM_BIND_COUNT; i++) {
        if (!strcmp(k, kBindKey[i])) {
            int vs = key_to_vsrc(v);
            if (vs != VS_NONE) s_bind[i] = vs;
            return;
        }
    }
    for (i = 0; i < MP5S_COUNT; i++) {
        const mp5s_desc* d = &kTable[i];
        if (strcmp(k, d->key)) continue;
        if (d->is_scale) {
            char* end; long x = strtol(v, &end, 10);
            if (end != v && *end == 0 && x >= 1 && x <= 10) s_val[i] = (int) x;
        } else {
            int c;
            for (c = 0; c < d->nchoice; c++)
                if (!strcmp(v, d->choice[c])) { s_val[i] = c; break; }
        }
        return;
    }
}

static void sync_base(void)
{
    memcpy(s_base, s_val, sizeof s_val);
    memcpy(s_bind_base, s_bind, sizeof s_bind);
    memcpy(s_name_base, s_name, sizeof s_name);
    if (!s_run_set) { memcpy(s_run, s_val, sizeof s_val); s_run_set = 1; }   /* the first load is what this run started with */
}

static int s_unread;   /* the file is there and the card did not give it: this run has the defaults, and they must not be written over it */
static int file_gone(const char* path)
{
    char side[300];
    if (mp5_safe_there(path) != 0) return 0;
    snprintf(side, sizeof side, "%s.tmp", path); if (mp5_safe_there(side) != 0) return 0;
    snprintf(side, sizeof side, "%s.bak", path); return mp5_safe_there(side) == 0;
}

void mp5s_load(void)
{
    const char* path = mp5s_path();
    FILE* f;
    char line[200];
    int tries;
    s_loaded = 1;
    for (tries = 0; tries < 5; tries++) {   /* (a card that has just woken up refuses reads for a moment) */
        if (tries) usleep(150000);
        defaults();
        s_party[0] = 0;
        s_dirty = 0;
        (void) mp5_safe_recover_file(path);
        f = fopen(path, "r");
        s_unread = !f && !file_gone(path);
        if (f) {
            while (fgets(line, sizeof line, f)) parse_line(line);
            s_unread = ferror(f) != 0;
            fclose(f);
        }
        if (!s_unread) break;
    }
    if (s_unread) { defaults(); s_party[0] = 0; }
    sync_base();
}

/* Saving after a start that could not read the file: read it now, and put on top what the player has changed since.  0 = it still cannot be read */
static int read_late(void)
{
    int v[MP5S_COUNT], b[MP5S_COUNT], bv[MP5_CUSTOM_BIND_COUNT], bb[MP5_CUSTOM_BIND_COUNT], i;
    char party[sizeof s_party], name[sizeof s_name];
    const int name_new = strcmp(s_name, s_name_base) != 0;
    memcpy(v, s_val, sizeof v); memcpy(b, s_base, sizeof b); memcpy(bv, s_bind, sizeof bv); memcpy(bb, s_bind_base, sizeof bb);
    memcpy(party, s_party, sizeof party); memcpy(name, s_name, sizeof name);
    mp5s_load();
    for (i = 0; i < MP5S_COUNT; i++) if (v[i] != b[i]) s_val[i] = v[i];
    for (i = 0; i < MP5_CUSTOM_BIND_COUNT; i++) if (bv[i] != bb[i]) s_bind[i] = bv[i];
    if (name_new) memcpy(s_name, name, sizeof s_name);
    if (party[0]) memcpy(s_party, party, sizeof s_party);   /* (empty after the failed start, so this one is newer) */
    s_dirty = 1;
    return !s_unread;
}

static void ensure(void) { if (!s_loaded) mp5s_load(); }

int mp5s_get(int id) { ensure(); return (id >= 0 && id < MP5S_COUNT) ? s_val[id] : 0; }
int mp5s_is_default(int id) { return mp5s_get(id) == kTable[id].def; }
int mp5s_dirty(void)
{
    ensure();
    return memcmp(s_base, s_val, sizeof s_val) != 0 ||
           memcmp(s_bind_base, s_bind, sizeof s_bind) != 0 ||
           strcmp(s_name_base, s_name) != 0;   /* unsaved changes (a value changed and put back is not a change) */
}

int mp5s_needs_restart(void)
{
    int i;
    ensure();
    for (i = 0; i < MP5S_COUNT; i++) if (kTable[i].next_start && s_val[i] != s_run[i]) return 1;
    return 0;
}

void mp5s_discard(void)
{
    ensure();
    memcpy(s_val, s_base, sizeof s_val);
    memcpy(s_bind, s_bind_base, sizeof s_bind);
    memcpy(s_name, s_name_base, sizeof s_name);
    s_dirty = 0;
}

static mp5s_status s_status;   /* mp5s_set_status */
int mp5s_set(int id, int value)
{
    ensure();
    if (id < 0 || id >= MP5S_COUNT) return 0;
    value = clamp_value(id, value);
    if (s_val[id] != value) { s_val[id] = value; s_dirty = 1; }
    return value;
}

void mp5s_reset(void)
{
    ensure();
    defaults();
    s_dirty = 1;
}

int mp5s_save(void)
{
    const char* path = mp5s_path();
    char buf[2048];
    int pos = 0, cap = (int) sizeof buf;
    int i, any = 0;
    ensure();
    if (s_unread && !read_late()) return 0;
    for (i = 0; i < MP5S_COUNT; i++) if (s_val[i] != kTable[i].def) any = 1;
    for (i = 0; i < MP5_CUSTOM_BIND_COUNT; i++) if (s_bind[i] != kBindDef[i]) any = 1;
    if (s_name[0] || s_party[0]) any = 1;
    if (!any) {
        mp5_safe_remove_file(path);         /* nothing differs: no file */
        mp5_safe_remove_sidecars(path);     /* remove .bak/.tmp so recovery never resurrects stale settings */
        s_dirty = 0;
        memcpy(s_base, s_val, sizeof s_val);
        memcpy(s_bind_base, s_bind, sizeof s_bind);
        memcpy(s_name_base, s_name, sizeof s_name);
        return 1;
    }
    pos += snprintf(buf + pos, (size_t) (cap - pos), "# " GAME_NAME " for PS Vita: only settings that differ from the default are listed.\n");
    for (i = 0; i < MP5S_COUNT && pos < cap; i++) {
        const mp5s_desc* d = &kTable[i];
        if (s_val[i] == d->def) continue;
        if (d->is_scale) pos += snprintf(buf + pos, (size_t) (cap - pos), "%s=%d\n", d->key, s_val[i]);
        else pos += snprintf(buf + pos, (size_t) (cap - pos), "%s=%s\n", d->key, d->choice[s_val[i]]);
    }
    for (i = 0; i < MP5_CUSTOM_BIND_COUNT && pos < cap; i++) {
        const char* vk;
        if (s_bind[i] == kBindDef[i]) continue;
        vk = vsrc_to_key(s_bind[i]);
        if (vk) pos += snprintf(buf + pos, (size_t) (cap - pos), "%s=%s\n", kBindKey[i], vk);
    }
    if (s_name[0] && pos < cap) pos += snprintf(buf + pos, (size_t) (cap - pos), "player_name=%s\n", s_name);
    if (s_party[0] && pos < cap) pos += snprintf(buf + pos, (size_t) (cap - pos), "last_party=%s\n", s_party);
    if (pos <= 0 || pos >= cap) return 0;
    if (!mp5_safe_write_file(path, buf, (size_t) pos)) return 0;
    s_dirty = 0;
    memcpy(s_base, s_val, sizeof s_val);
    memcpy(s_bind_base, s_bind, sizeof s_bind);
    memcpy(s_name_base, s_name, sizeof s_name);
    return 1;
}

const char* mp5s_value_text(int id, char* buf, int n)
{
    int v = mp5s_get(id);
    if (kTable[id].is_scale) snprintf(buf, n, "%d", v);
    else snprintf(buf, n, "%s", kLabel[id][v]);
    return buf;
}

const char* mp5s_player_name(void) { ensure(); return s_name; }
int mp5s_set_player_name(const char* name)
{
    char t[MP5S_NAME_MAX];
    int n;
    ensure();
    n = clean_name(t, name);
    if (strcmp(t, s_name)) { memcpy(s_name, t, sizeof s_name); s_dirty = 1; }
    return n;
}
int mp5s_relay_only(void) { return mp5s_get(MP5S_CONNECTION) == 1; }
int mp5s_input_delay_frames(void) { int v = mp5s_get(MP5S_DELAY); return v <= 0 ? 0 : v; }   /* choices Auto,1..4 */
int mp5s_ping_hud(void) { return mp5s_get(MP5S_PING) == 1; }

int mp5s_stick_scale_pct(void) { return 60 + 10 * (mp5s_get(MP5S_STICK) - 1); }
int mp5s_deadzone_pct(void) { return 4 + mp5s_get(MP5S_DEADZONE) * 2; }
int mp5s_zoom_pct(void)
{
    static const int kPct[6] = { 100, 105, 110, 115, 120, 95 };
    int v = mp5s_get(MP5S_ZOOM);
    return (v >= 0 && v < 6) ? kPct[v] : 100;
}
int mp5s_autoq_enabled(void) { return mp5s_get(MP5S_AUTOQ) == 0; }
int mp5s_unlock_all(void) { return mp5s_get(MP5S_UNLOCK) == 1; }
int mp5s_fast_turns(void) { return mp5s_get(MP5S_TURNS) == 1; }
int mp5s_party_last_used(void) { return mp5s_get(MP5S_PARTY) == 1; }
int mp5s_shake_off(void) { return mp5s_get(MP5S_SHAKE) == 1; }
const char* mp5s_last_party(void) { ensure(); return s_party; }
int mp5s_keep_last_party(const char* text)
{
    char old[MP5S_PARTY_MAX];
    ensure();
    memcpy(old, s_party, sizeof old);
    take_party(text);
    if (!strcmp(old, s_party)) return 1;
    if (!mp5s_dirty()) return mp5s_save();
    return 1;   /* the Settings page is open with unsaved changes (it never is in the party setup): the next save writes it */
}
int mp5s_widescreen_mode(void) { return mp5s_get(MP5S_ASPECT) == MP5_ASPECT_43 ? 0 : 1; }
int mp5s_hud_edges(void) { return mp5s_get(MP5S_HUD) == MP5_HUD_EDGES; }
int mp5s_movies_fill(void) { return mp5s_get(MP5S_MOVIES) == MP5_MOVIES_FILL; }
int mp5s_volume_pct(int id) { return mp5s_get(id) * 10; }

int mp5s_custom_bind_get(int gc_role)
{
    ensure();
    return (gc_role >= 0 && gc_role < MP5_CUSTOM_BIND_COUNT) ? s_bind[gc_role] : VS_NONE;
}

void mp5s_custom_bind_set(int gc_role, int vita_src)
{
    ensure();
    if (gc_role < 0 || gc_role >= MP5_CUSTOM_BIND_COUNT || !vsrc_to_key(vita_src)) return;
    if (s_bind[gc_role] != vita_src) { s_bind[gc_role] = vita_src; s_dirty = 1; }
}

void mp5s_custom_bind_reset(void)
{
    int i;
    ensure();
    for (i = 0; i < MP5_CUSTOM_BIND_COUNT; i++) {
        if (s_bind[i] != kBindDef[i]) { s_bind[i] = kBindDef[i]; s_dirty = 1; }
    }
}

const char* mp5s_custom_bind_action_name(int gc_role)
{
    return (gc_role >= 0 && gc_role < MP5_CUSTOM_BIND_COUNT) ? kBindAction[gc_role] : "";
}

#ifdef __GNUC__
extern const char* melee_cfg_get(const char* key) __attribute__((weak));   /* vita_config.c; absent on the host build */
#endif
static const char* s_env_set[16];
static int s_env_n;
static int tester_set(const char* key)
{
    const char* v;
#ifdef __GNUC__
    if (melee_cfg_get) { v = melee_cfg_get(key); return v && *v; }
#endif
    v = getenv(key);
    return v && *v;
}
static void env_put(const char* key, const char* val)
{
    if (tester_set(key) || s_env_n >= 16) return;
    setenv(key, val, 1);
    s_env_set[s_env_n++] = key;
}

void mp5s_apply_env(void)
{
    int i;
    ensure();
    for (i = 0; i < s_env_n; i++) unsetenv(s_env_set[i]);   /* what an earlier call set (a setting may have gone back to its default) */
    s_env_n = 0;
    /* Aspect: no environment here; runtime/widescreen.c reads mp5s_widescreen_mode() live unless MP5_ASPECT / MP5_WIDESCREEN is set */
    if (mp5s_get(MP5S_SCREEN) == 1) env_put("MP5_VITA_STRETCH", "1");
    if (mp5s_get(MP5S_AA) == 1) env_put("GXV_RENDER_MSAA", "0");
    if (mp5s_get(MP5S_AA) == 1) env_put("MP5_MSAA", "1");           /* the direct-GXM back end (the Vita build) reads MP5_MSAA, not GXV_RENDER_MSAA; 1 = off */
    if (mp5s_get(MP5S_AUTOQ) == 1) env_put("MP5_GXM_AUTOQ", "0");    /* gxm_core.cpp: 0 disables Auto-60 MSAA step-down */
    if (mp5s_get(MP5S_ART2D) == 1) env_put("GXV_SHARP2D", "0");
    if (mp5s_get(MP5S_MIPS) == 1) env_put("GXV_AUTOMIP", "0");
    if (mp5s_get(MP5S_SHADOWS) == 1) env_put("GXV_SHADOW_FULL", "0");
    if (mp5s_get(MP5S_PERF) == 1) env_put("MP5_PACE_CATCHUP", "0");
    if (mp5s_get(MP5S_PERF) == 1) env_put("MP5_SKIP_DRAW", "0");     /* runtime/skip_draw.c: with undrawn steps on, the pacer ignores the catch-up switch */
    /* 500 MHz is the default, as in MP5, and sets nothing here: with PSVshellPlus installed the game writes its own profile and restarts once
     * (vita_psvshell.c); without it nothing is written and the console gives 444 / 222 MHz.  The other two ask for no profile, and one this game wrote goes. */
    if (mp5s_get(MP5S_CLOCKS) != MP5S_CLOCKS_FAST) { env_put("MP5_PSVSHELL", "0"); env_put("MP5_ARM_MHZ", "444"); }
    if (mp5s_get(MP5S_CLOCKS) == MP5S_CLOCKS_SYSTEM) env_put("MP5_CLOCKS_SYSTEM", "1");   /* no ARM / bus / GPU / crossbar request (vita_clocks.c) */
    if (mp5s_get(MP5S_CORE4) == 1) env_put("core3", "0");
    if (mp5s_get(MP5S_AUDIO_RATE) == 1) env_put("MP5_AUDIO_OUT_RATE", "32000");   /* vita_audio_sink.c: SceAudio port at 32 kHz, no 32 -> 48 kHz conversion */
    if (mp5s_get(MP5S_BOOTCHECK) == 1) env_put("MP5_REQUIRE_OC", "0");
}

void mp5s_set_status(const mp5s_status* st) { if (st) s_status = *st; }

static char s_disc_name[96], s_disc_fmt[32];
static int s_disc_slow;
void mp5s_set_disc(const char* file_name, const char* format, int slow)
{
    snprintf(s_disc_name, sizeof s_disc_name, "%s", file_name ? file_name : "");
    snprintf(s_disc_fmt, sizeof s_disc_fmt, "%s", format ? format : "");
    s_disc_slow = s_disc_name[0] ? slow : 0;
}
int mp5s_about_convert_row(void) { return s_disc_name[0] && s_disc_slow; }

int mp5s_about_line(int i, char* buf, int n)
{
    if (s_disc_name[0]) {   /* "Disc image: <file> (<format>)" takes the place of the "Settings are kept in ..." line (index 6): the About window has no room for one more line */
        if (i == 6) {
            /* one line of the window is 46 letters: a longer one wraps and pushes the last lines into each other */
            const int l = (int) strlen(s_disc_name);
            int room = 46 - (int) strlen("Disc:  ()") - (int) strlen(s_disc_fmt);
            if (room < 16) room = 16;
            if (l > room) {
                const int tail = (room - 3) / 2, head = room - 3 - tail;
                snprintf(buf, n, "%sDisc: %.*s...%s (%s)", s_disc_slow ? "!" : "-", head, s_disc_name, s_disc_name + l - tail, s_disc_fmt);
            } else snprintf(buf, n, "%sDisc: %s (%s)", s_disc_slow ? "!" : "-", s_disc_name, s_disc_fmt);
            return 1;
        }
    }
    const mp5s_status* s = &s_status;
    char t[96];
    switch (i) {
        case 0: snprintf(buf, n, GAME_NAME " for PS Vita"); return 1;
        case 1: snprintf(buf, n, "-Version %s. Bring your own game disc.", MP5S_VERSION); return 1;
        case 2:
            if (!s->known) snprintf(buf, n, "-Speed: not measured yet");
            else if (s->arm_mhz >= 470) snprintf(buf, n, "Processor: %d MHz  (fast)", s->arm_mhz);
            else if (s->arm_mhz >= 430) snprintf(buf, n, "Processor: %d MHz", s->arm_mhz);   /* 444: what every console gives */
            else snprintf(buf, n, "!Processor: %d MHz  (slower than usual)", s->arm_mhz);
            return 1;
        case 3:
            if (!s->known) return snprintf(buf, n, "-Graphics: 222 MHz when fast"), 1;
            snprintf(buf, n, s->gpu_mhz >= 200 ? "Graphics: %d MHz  (fast)" : "!Graphics: %d MHz  (slower than usual)", s->gpu_mhz);
            return 1;
        case 4:
            if (!s->known) snprintf(buf, n, "-Fourth core: not checked yet");
            else if (s->fourth_core) snprintf(buf, n, "Fourth core: in use  (CapUnlocker)");
            else snprintf(buf, n, mp5s_get(MP5S_CORE4) ? "-Fourth core: off in Settings" : "!Fourth core: not available (needs CapUnlocker)");
            return 1;
        case 5:
            snprintf(t, sizeof t, "%s%s", s->known && s->pstv ? "PS TV / Vita TV" : "PS Vita", "");
            snprintf(buf, n, "-%s. PSVshellPlus %s.", t, s->psvshell ? "found" : "not found");
            return 1;
        case 6: snprintf(buf, n, "-Settings are kept in " GAME_DATA_ROOT "/config.ini"); return 1;
        case 7: snprintf(buf, n, "-Made with AI assistance (Claude, by Anthropic)."); return 1;
        case 8: snprintf(buf, n, "-Not made by or connected to Nintendo."); return 1;
        default: return 0;
    }
}
