/* The few calls of Mario Party 4's game code (Party Board's tree) that the shared runtime does not have: aurora's object clean-up, Party Board's
 * settings queries, and C_ names of maths the runtime has under its PS names. */
#include <dolphin.h>
#include <stdlib.h>
#include "port/settings.h"
#include "host.h"

int PortUnlockAll(void);   /* unlock_all.c: Settings > Game > Unlock Everything, never in a network session */

bool partyboard_settings_enableTurboKeybind(void) { return false; }
bool partyboard_settings_skipBootSequence(void) { return false; }
bool partyboard_settings_unlock_all_minigames(void) { return PortUnlockAll() != 0; }
bool partyboard_settings_unlock_bowsers_gnarly_party(void) { return PortUnlockAll() != 0; }

/* our texture objects own nothing (the renderer keys its cache on the image address and contents) */
void GXDestroyTexObj(GXTexObj *obj) { (void)obj; }
void GXDestroyTlutObj(GXTlutObj *obj) { (void)obj; }

void PPCHalt(void) { host_log("PPCHalt"); abort(); }

extern s16 GwLanguage;
u8 OSGetLanguage(void) { return (u8) GwLanguage; }   /* the Settings language (1 = English, 3 = French on the European disc); Japanese is not offered */

void C_QUATMultiply(const Quaternion *p, const Quaternion *q, Quaternion *pq) { PSQUATMultiply(p, q, pq); }
void C_QUATNormalize(const Quaternion *s, Quaternion *u) { PSQUATNormalize(s, u); }
void C_QUATInverse(const Quaternion *s, Quaternion *inv) { PSQUATInverse(s, inv); }
f32 C_VECDistance(const Vec *a, const Vec *b) { return PSVECDistance(a, b); }

void __GXAbortWaitPECopyDone(void) {}   /* soft reset (src/game/sreset.c): no pixel engine copy to wait for */
