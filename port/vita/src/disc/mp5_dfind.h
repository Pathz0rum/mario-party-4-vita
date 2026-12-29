/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Finds the player's Mario Party 4 disc dump without exact naming.  Portable C (directory listing and file access come in through Mp5DFindOps), so the
 * host test runs the very code the console runs on a temporary folder tree.
 *   - looks at every file with a disc extension (.iso .gcm .rvz .wia .ciso .gcz .nkit, case-insensitive; "x.nkit.iso" is an .iso) in the places the console
 *     list gives, in that order: the first place that holds a usable dump wins, and inside one place the plainest container (ISO before RVZ ...)
 *   - judges each file by what is INSIDE it (container magic, then the game ID in the disc header), never by its name
 *   - a dump of another game / region is reported with its game ID; a copy that stops early ("last file of the FST ends past the image") is reported as
 *     truncated; a container we cannot read (Wii disc, PURGE, a PSP CISO ...) says what it is */
#ifndef MP5_VITA_DFIND_H
#define MP5_VITA_DFIND_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "mp5_dimg.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*Mp5DFindEmit)(void* ec, const char* name, int is_dir, uint64_t size);

typedef struct Mp5DFindOps {
    void* ctx;
    /* calls emit for every entry of dir; 0 = listed, < 0 = no such folder */
    int (*list)(void* ctx, const char* dir, Mp5DFindEmit emit, void* ec);
    /* opens a file for reading: fills *io (its ctx stays valid until close) and the size; 0 = ok */
    int (*open)(void* ctx, const char* path, Mp5DImgIO* io, uint64_t* size, void** handle);
    void (*close)(void* ctx, void* handle);
} Mp5DFindOps;

typedef enum Mp5DFindResult {
    MP5_FIND_OK = 0,
    MP5_FIND_NONE,          /* no file with a disc extension in any place */
    MP5_FIND_NOT_DISC,      /* files with a disc extension, none of them a GameCube disc image (detail names the first) */
    MP5_FIND_WRONG_GAME,    /* a GameCube disc image of another game or region: game_id says which */
    MP5_FIND_TRUNCATED,     /* the right game, a copy that is not complete */
    MP5_FIND_UNSUPPORTED,   /* a container we do not read; detail says why */
    MP5_FIND_DAMAGED        /* the right kind of file, but its tables or file table are broken, or it cannot be read */
} Mp5DFindResult;

typedef struct Mp5DFound {
    Mp5DFindResult res;
    char path[260];            /* the chosen file (OK), or the file the problem is about */
    Mp5DImgFormat fmt;
    char game_id[8];           /* 6 characters of the disc header ("GMPE01"); for WRONG_GAME the ID that was found */
    uint64_t file_size, disc_size;
    char detail[200];          /* a short line for the screen's last row */
    unsigned files_seen;       /* files with a disc extension that were looked at */
} Mp5DFound;

#include "../../../include/port/game_id.h"
/* the disc IDs the port accepts: GMPE01 (USA, the base game) and GMPP01 (PAL, for the French overlay).  Anything else is WRONG_GAME. */
#define MP5_DFIND_WANTED GAME_DISC_ID
#define MP5_DFIND_WANTED_EUR GAME_DISC_ID_EUR
static inline int mp5_dfind_id_ok(const char* id6) { return memcmp(id6, MP5_DFIND_WANTED, 6) == 0 || memcmp(id6, MP5_DFIND_WANTED_EUR, 6) == 0; }

/* explicit: a file named by config.txt (disc_iso= / disc_root=), tried first; may be NULL.  dirs: places in priority order (trailing slash optional);
 * dirs_deep[i] != 0 also looks one folder level down (ux0:data/mp4/<anything>/, ux0:download/<anything>/). */
void mp5_dfind(const Mp5DFindOps* ops, const char* explicit_path, const char* const* dirs, const unsigned char* dirs_deep, unsigned ndirs, Mp5DFound* out);
int mp5_dfind_has_disc_ext(const char* name);   /* .iso .gcm .rvz .wia .ciso .gcz .nkit, case-insensitive */

/* Judges one file: the same checks mp5_dfind makes per candidate (container, game ID, file table inside the image, nothing past the end of the file). */
void mp5_dfind_judge(const Mp5DFindOps* ops, const char* path, Mp5DFound* out);

#ifdef __cplusplus
}
#endif
#endif
