/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Mario Party 4 port: player settings (V2b).  Plain C, no game or SDK headers, so the host build, the Vita build and the unit test share it.
 * File: ux0:data/mp4/config.ini on the Vita, $MP5_CONFIG or ./mp4_config.ini on the host.  Rules (Vita settings conventions):
 *   - the first choice of a row is its default; a 1-10 scale has its default in the table; nothing is written until a value differs,
 *   - only values that differ from the default are stored (back to all-default deletes the file, unless a party was played: last_party stays), unknown keys / bad values are ignored,
 *   - at most 5 rows per page.
 */
#ifndef MP5_SETTINGS_H
#define MP5_SETTINGS_H
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    /* page 0: Controls (Layout, Stick Sensitivity, Stick Dead Zone, Vibration, D-pad Moves); page 1: Vita (Rear Touch, Extra Controllers, Touch Screen, Performance Overlay, Ping Display) */
    MP5S_LAYOUT = 0,   /* Standard, Nintendo-style, Custom */
    MP5S_REAR,         /* Off, Z, L and R halves   (Vita handheld only) */
    MP5S_STICK,        /* 1-10, 5 normal */
    MP5S_DEADZONE,     /* 1-10, 3 normal (10%; 4 + v * 2 => 6%..24%) */
    MP5S_VIBRATION,    /* On, Off                  (PS TV with DualShock pads; a handheld Vita has no motor, the setting then does nothing) */
    MP5S_TOUCH,        /* On, Off: front-screen shortcuts for menus (Vita handheld only) */
    MP5S_DPAD,         /* On, Off: the D-pad also drives the main stick (the GameCube game ignores the D-pad) */
    MP5S_PADS,         /* Auto, Mirror Player 1, Own Players: what a Bluetooth pad that a plugin (ds34vita / MiniVitaTV) adds to a handheld Vita is (pad_plan_core.h) */
    /* page 2: Sound */
    MP5S_MUSIC,        /* 1-10, 10 full */
    MP5S_SFX,          /* 1-10, 10 full */
    MP5S_AUDIO_RATE,   /* Sound Output: Standard = 48 kHz (the console's rate; the game's 32 kHz mix is converted), 32 kHz (sent as is; falls back to 48 kHz if the port is refused)  (next start) */
    /* page 3: Picture */
    MP5S_ASPECT,       /* 16:9 (native: every scene fills 960x544), 4:3 (original: everything pillarboxed)   (E3: PortWsSetMode) */
    MP5S_HUD,          /* HUD: Screen edges (side HUD elements move out to the screen edges in 16:9), Centred (they stay in the 4:3 layout) */
    MP5S_MOVIES,       /* Movies: Fill (zoom to 16:9, small top/bottom crop), Fit (whole picture, blurred sides) */
    MP5S_ZOOM,         /* Screen Zoom: 100%, 105%, 110%, 115%, 120%, 95% */
    MP5S_FPS,          /* performance overlay: Off, FPS, Detailed (fps + frame time + heap) */
    MP5S_SCREEN,       /* Fit (4:3), Full screen */
    /* page 5: Graphics */
    MP5S_AA,           /* 2x, Off  (next start) */
    MP5S_AUTOQ,        /* Adaptive Smoothing: On, Off  (next start; MP5_GXM_AUTOQ) */
    MP5S_ART2D,        /* Sharp Text: On, Off: 2D art held at twice its size (GXV_SHARP2D; docs/GRAPHICS.md) */
    MP5S_MIPS,         /* Steady Textures: On, Off: mip levels for the textures that have none (GXV_AUTOMIP)  (next start) */
    MP5S_SHADOWS,      /* Clear Shadows: On, Off: the shadow map kept at the size it is drawn (GXV_SHADOW_FULL) */
    /* page 4: Speed */
    MP5S_PERF,         /* Auto 60 (catches up a late frame), Steady (a late frame slows the game down, like a GameCube)  (MP5_PACE_CATCHUP) */
    MP5S_CLOCKS,       /* 500 MHz (default) through a PSVshellPlus profile, 444 without the plug-in; 444 MHz: no profile; System: the console's own clocks  (next start) */
    MP5S_CORE4,        /* On (needs CapUnlocker), Off  (next start) */
    MP5S_BOOTCHECK,    /* check the clocks and the fourth core at start: On, Off */
    /* page 1 again: the in-game ping display (P12b, port/net/ui/ping_hud.c) */
    MP5S_PING,         /* Off, On: a small ping / quality readout in a corner while an online or Same Wi-Fi party runs */
    /* Online Settings (page MP5S_PAGE_ONLINE, shown by the Multiplayer hub, not by the Settings tabs; P12c / M1-4) */
    MP5S_CONNECTION,   /* Auto, Relay Only: Relay Only never offers a direct path (hides your address from other players) */
    MP5S_DELAY,        /* Input Delay: Auto, 1, 2, 3, 4 frames */
    /* page 6: Game */
    MP5S_UNLOCK,       /* Unlock Everything: Off, On: the game's unlock flags read as earned; the flags and the save are not touched (runtime/unlock_all.c) */
    MP5S_TURNS,        /* Computer Turns: Normal, Fast: two steps per picture in a COM's turn on a board; not in a network session (runtime/play_options.c) */
    MP5S_PARTY,        /* Party Setup: Standard, Last Used: the setup screens open with the last party's choices (runtime/play_options.c) */
    MP5S_SHAKE,        /* Screen Shake: On, Off: camera shakes are left out of the picture, the game's cameras are not touched (runtime/play_options.c) */
    MP5S_LANGUAGE,     /* Language: English, Francais: the text of the game (French needs the European disc, GMPP01; the overlay is made from it; next start) */
    MP5S_COUNT
} mp5s_id;

#define MP5S_PAGES 7          /* pages with rows: Controls, Vita, Sound, Picture, Speed, Graphics, Game */
#define MP5S_INFO_PAGE MP5S_PAGES   /* the page after them is About: read-only lines, no rows */
#define MP5S_TABS (MP5S_PAGES + 1)
#define MP5S_ROWS_MAX 5
#define MP5S_PAGE_ONLINE 9    /* rows of the hub's Online Settings page: mp5s_page_rows(MP5S_PAGE_ONLINE, ...); not a Settings tab */
#define MP5S_PARTY_MAX 64     /* last_party in config.ini */
#define MP5S_NAME_MAX 16      /* player name: at most 15 characters (MP5NET_NAME_MAX includes the NUL) */
#define MP5_CUSTOM_BIND_COUNT 8

enum { MP5_LAYOUT_STANDARD = 0, MP5_LAYOUT_NINTENDO = 1, MP5_LAYOUT_CUSTOM = 2 };
enum { MP5_REAR_OFF = 0, MP5_REAR_Z = 1, MP5_REAR_LR = 2 };
enum { MP5_ASPECT_AUTO = 0 /* = 16:9 native, kept for the old name */, MP5_ASPECT_169 = 0, MP5_ASPECT_43 = 1 };
enum { MP5_HUD_EDGES = 0, MP5_HUD_CENTRED = 1 };
enum { MP5_MOVIES_FILL = 0, MP5_MOVIES_FIT = 1 };
enum { MP5_PERF_OFF = 0, MP5_PERF_FPS = 1, MP5_PERF_DETAIL = 2 };

enum { MP5S_CLOCKS_FAST, MP5S_CLOCKS_STANDARD, MP5S_CLOCKS_SYSTEM };   /* values of MP5S_CLOCKS */

typedef struct {
    const char* key;        /* config.ini key */
    const char* name;       /* row name, at most 24 characters */
    const char* help;       /* one line, shown under the rows */
    int page;
    int is_scale;           /* 1: values 1..10, else choice 0..nchoice-1 */
    int def;                /* default value */
    int nchoice;
    const char* choice[6];  /* choice names (also the file values) */
    int next_start;         /* 1: applies at the next start */
} mp5s_desc;

const mp5s_desc* mp5s_info(int id);
int mp5s_page_rows(int page, int* ids /* out, up to MP5S_ROWS_MAX */);
const char* mp5s_page_title(int page);   /* also for MP5S_INFO_PAGE ("About") */

/* What the platform measured at start (the Vita main fills it in once the clocks and the fourth core are settled; the host build leaves it unset). */
typedef struct {
    int known;          /* 0: nothing measured (About then says so) */
    int arm_mhz;        /* measured ARM clock */
    int gpu_mhz;
    int psvshell;       /* PSVshellPlus found */
    int fourth_core;    /* CapUnlocker: the fourth core was proven usable */
    int pstv;           /* PS TV / Vita TV */
} mp5s_status;
void mp5s_set_status(const mp5s_status* st);
/* The disc image the game reads (the Vita's first-run check fills it in once the dump was found; before that About says nothing about the disc).  `format` is a
 * short word ("ISO", "GCZ", "RVZ, zstd"); slow = 1 when reading that format is slow and "Convert for faster loading" is offered. */
void mp5s_set_disc(const char* file_name, const char* format, int slow);
int mp5s_about_convert_row(void);        /* 1: About shows the "Convert for faster loading" row (the disc is a slow format) */
#define MP5S_ABOUT_CONVERT_LABEL "Convert for faster loading"
/* The About page: line i (0..), text in buf; returns 0 past the last line.  A line starting with '!' is a warning (needs attention), '-' a plain note. */
int mp5s_about_line(int i, char* buf, int n);

void mp5s_set_path(const char* path);    /* optional: before load */
const char* mp5s_path(void);
void mp5s_load(void);                    /* once at start; missing file = all defaults */
int mp5s_get(int id);
int mp5s_set(int id, int value);         /* clamps; returns the stored value; does not write the file */
int mp5s_save(void);                     /* writes (or deletes the file when all default); 1 ok */
void mp5s_reset(void);                   /* all back to defaults (call mp5s_save to persist) */
int mp5s_is_default(int id);
int mp5s_dirty(void);                    /* 1 when a value differs from what was last loaded or saved (unsaved changes) */
int mp5s_needs_restart(void);            /* 1 when a row marked "next start" differs from what this run started with */
void mp5s_discard(void);                 /* unsaved changes back to the last loaded / saved values (nothing is written) */
const char* mp5s_value_text(int id, char* buf, int n); /* "Standard", "7" ... */

/* Online Settings values (P12c).  The player name is text, so it is not a row of the table: key player_name in config.ini, "" (not stored) = the default
 * name (the account name, else "Player").  Only printable ASCII is kept; '=', '#' and ';' are dropped.  It takes part in dirty / discard / reset / save. */
const char* mp5s_player_name(void);                     /* "" when unset */
int mp5s_set_player_name(const char* name);             /* sanitizes and stores; returns the stored length; does not write the file */
int mp5s_relay_only(void);                              /* 1 = Connection is Relay Only */
int mp5s_input_delay_frames(void);                      /* 0 = Auto, else 1..4 (the engine's Mp5netConfig.delay / mp5net_set_delay) */
int mp5s_ping_hud(void);                                /* 1 = show the ping display */

/* Derived values for the engine */
int mp5s_stick_scale_pct(void);          /* 60..150, 100 at the default */
int mp5s_deadzone_pct(void);             /* 6..24, 10 at the default (4 + v * 2) */
int mp5s_zoom_pct(void);                 /* 100, 105, 110, 115, 120, 95 */
int mp5s_autoq_enabled(void);            /* 1 = Adaptive Smoothing is On (default) */
int mp5s_unlock_all(void);               /* 1 = Unlock Everything is On (the game asks PortUnlockAll(), which also looks at the network session) */
int mp5s_fast_turns(void);               /* 1 = Computer Turns is Fast */
int mp5s_party_last_used(void);          /* 1 = Party Setup is Last Used */
int mp5s_shake_off(void);                /* 1 = Screen Shake is Off */
/* The last party's setup, a line of numbers (runtime/play_options.c reads and checks it), key last_party in config.ini; "" = none yet.  It is no setting: it
 * is written at once, takes no part in dirty / discard, and Reset to Defaults keeps it. */
const char* mp5s_last_party(void);
int mp5s_keep_last_party(const char* text);   /* 1 = kept (also when nothing changed) */
int mp5s_volume_pct(int id);             /* MUSIC / SFX: 0..100 (value * 10) */
/* E3 mode for PortWsSetMode (0 everything 4:3, 1 = 16:9 native) from the Aspect row */
int mp5s_widescreen_mode(void);
int mp5s_hud_edges(void);      /* 1 = Settings > HUD is Screen edges (default) */
int mp5s_movies_fill(void);    /* 1 = Settings > Movies is Fill (default) */
/* Custom controls bindings for MP5_LAYOUT_CUSTOM (gc_role 0..7: A, B, X, Y, Z, L, R, Start; vita_src: VS_* in controls_layout.h) */
int mp5s_custom_bind_get(int gc_role);
void mp5s_custom_bind_set(int gc_role, int vita_src);
void mp5s_custom_bind_reset(void);
const char* mp5s_custom_bind_action_name(int gc_role);
/* Puts the choices that the platform layer reads from the environment into it (MP5_VITA_STRETCH, GXV_RENDER_MSAA, MP5_MSAA, MP5_GXM_AUTOQ, MP5_PACE_CATCHUP, MP5_PSVSHELL, MP5_ARM_MHZ,
 * MP5_CLOCKS_SYSTEM, core3, MP5_REQUIRE_OC).  Call after mp5_config_load and mp5s_load, before the clocks start; safe to call again after a change.
 * A key the tester set in config.txt or the environment is left alone. */
void mp5s_apply_env(void);

#ifdef __cplusplus
}
#endif
#endif
