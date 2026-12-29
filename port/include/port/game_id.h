/* Everything that says WHICH game this port is: disc id, title id, folders, names, network ids.  The rest of port/ was copied from
 * the Mario Party 5 port and takes these values from here only.  C, C++ and (the plain #defines) CMake read this file:
 * port/cmake/game_id.cmake parses the string defines, so keep one `#define NAME "value"` per line. */
#ifndef PORT_GAME_ID_H
#define PORT_GAME_ID_H

/* names shown to the player */
#define GAME_NAME "Mario Party 4"
#define GAME_SHORT "MP4"
#define GAME_APP_NAME "Mario Party 4 Vita"

/* the player's disc: GMPE01, revision 0 or 1 (byte 7 of the header) */
#define GAME_DISC_ID "GMPE01"
/* the European disc (PAL, GMPP01): the French overlay is read from it; the rest of the port reads the USA disc */
#define GAME_DISC_ID_EUR "GMPP01"
#define GAME_DISC_ID_CODE "GMPE"
#define GAME_DISC_MAKER "01"
#define GAME_DISC_REV_MAX 1
#define GAME_DISC_REV_OK(rev) ((unsigned)(rev) <= GAME_DISC_REV_MAX)

/* Vita application */
#define GAME_TITLE_ID "MP4V00001"
#define GAME_VPK_NAME "MarioParty4Vita"
#define GAME_DIR "mp4"
#define GAME_DATA_ROOT "ux0:data/mp4"

/* network: NEVER equal to the Mario Party 5 port's values, so the two games reject each other */
#define GAME_NET_PORT 24506
#define GAME_NET_PROTO 0x54
#define GAME_ADHOC_ID "MP4VT0001"
#define GAME_ADHOC_GROUP "MP4VITA1"
#define GAME_USER_AGENT "MP4Vita"
#define GAME_HTTP_HEADER "mp4"
#define GAME_SERVICE_HOST "mp4.psvita.dev"
#define GAME_VLINK_MAGIC_K 0x4D50344Bu /* "MP4K" */
#define GAME_VLINK_MAGIC_F 0x4D503446u /* "MP4F" */
#define GAME_VLINK_MAGIC_D 0x4D503444u /* "MP4D" */

#endif
