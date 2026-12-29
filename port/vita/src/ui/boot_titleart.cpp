// SPDX-License-Identifier: GPL-3.0-or-later
// Mario Party 4 Vita: the home-screen pictures from the player's own disc.  The package ships only our own art.  When the disc is first read,
// firstrun.c composes the title picture and its three LiveArea cuts (boot_disc.inc) and saves them as plain pixels in ux0:data/mp4/art.  The first
// time the title screen is up, this worker turns them into 8-bit PNGs and puts them in the shell's copy of this game's LiveArea files,
// ur0:appmeta/<TITLE_ID>/: icon0.png, pic0.png, livearea/contents/bg0.png and startup.png.  The home screen does not notice that files there change, so the
// LiveArea is also handed over with the system's own call for that (sceLiveAreaReplaceAllSync, seen working in our Mario Party 5 port): it is there
// when the game closes.  There is no such call for the round icon and the splash; they follow after a restart of the console.
//
// Before the first of them is replaced, the four pictures of the package are copied to ux0:data/mp4/art/shipped; without that copy nothing is written.
// MP5_ART_SOURCE=generic (or MP5_TITLEART=0) puts them back.  Every write is logged with its result.
//
// Seen on a real Vita (24 Dec 2026, four times): all four pictures written.  docs/LOOK.md says what to look at.
//
// What makes that safe: ordinary file calls only, no kernel code; only these four files of this one title; only where the install already made the
// folder; never the app database, never ux0:app; each file is written completely beside the old one and then renamed.  The same writes have run on real consoles in the Melee port.
//
// Every start it compares the icon the shell has with what it wrote last time (title.ver): after an update or a refresh the pictures are made again.
// The thread has the lowest user priority, needs about 3 MiB for a second or two and never touches the render path.  Failures only leave a log line.
#include "ui.h"
#include "boot.h"
#include "boot_titleart_core.h"

#include <malloc.h>
#include <psp2/appmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/sysmodule.h>

// Not in the SDK headers; exported by libSceLiveArea_stub (linked with SceLiveArea_stub_weak in port/cmake/vita.cmake).
extern "C" int sceLiveAreaReplaceAllSync(const char* dir, const char* id, const void* opt);

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

extern "C" int melee_cfg_int(const char* key, int fallback);
extern "C" void melee_vita_log_info(const char* format, ...);
extern "C" unsigned int _newlib_heap_size_user;

namespace {
using namespace mp5::titleart;

#define TA_LOG(...) melee_vita_log_info(__VA_ARGS__)
constexpr bool kRefresh = true;
constexpr size_t kMinHeapFree = 12u * 1024 * 1024;

std::atomic<int> g_titleUp{0}, g_blocked{0}, g_started{0};
std::atomic<unsigned> g_generation{0};  // bumped when title.rgba is replaced

long FileSize(const char* path) {
    SceIoStat st{};
    if (sceIoGetstat(path, &st) < 0 || !SCE_S_ISREG(st.st_mode) || st.st_size < 0) return -1;
    return static_cast<long>(st.st_size);
}
int g_error = 0;   // the console's code for the last step that failed
bool WriteAll(const char* path, const uint8_t* data, size_t size) {
    const SceUID f = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (f < 0) { g_error = f; return false; }
    size_t done = 0;
    bool ok = true;
    while (done < size) {
        const size_t piece = size - done < 65536 ? size - done : 65536;
        const int n = sceIoWrite(f, data + done, static_cast<SceSize>(piece));
        if (n <= 0) { g_error = n; ok = false; break; }
        done += static_cast<size_t>(n);
    }
    if (sceIoClose(f) < 0) ok = false;
    return ok && done == size;
}
// Written beside the target and renamed over it.  The console's rename need not replace an existing file, so an existing file is moved
// aside to `.bak` only after `.tmp` is completely written; `.bak` is removed after success or restored on rename failure.  Power lost between
// the two renames leaves the picture missing until the next start, which notices (CurrentBubbleSum) and writes it again.
bool ReplaceFile(const char* path, const uint8_t* data, size_t size) {
    g_error = 0;
    char temporary[128], backup[128];
    const int nTmp = std::snprintf(temporary, sizeof temporary, "%s.tmp", path);
    const int nBak = std::snprintf(backup, sizeof backup, "%s.bak", path);
    if (nTmp < 0 || static_cast<size_t>(nTmp) >= sizeof temporary || nBak < 0 || static_cast<size_t>(nBak) >= sizeof backup) return false;
    if (!WriteAll(temporary, data, size)) {
        sceIoRemove(temporary);
        return false;
    }
    SceIoStat st{};
    const bool hadOriginal = sceIoGetstat(path, &st) >= 0;
    if (hadOriginal) {
        sceIoRemove(backup);
        const int e = sceIoRename(path, backup);
        if (e < 0) {
            g_error = e;
            sceIoRemove(temporary);
            return false;
        }
    }
    const int e = sceIoRename(temporary, path);
    if (e >= 0) {
        if (hadOriginal) sceIoRemove(backup);
        return true;
    }
    g_error = e;
    sceIoRemove(temporary);
    if (hadOriginal) (void)sceIoRename(backup, path);
    return false;
}
bool ReadSmall(const char* path, char* out, size_t size) {
    const SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (f < 0) return false;
    const int n = sceIoRead(f, out, static_cast<SceSize>(size - 1));
    sceIoClose(f);
    if (n <= 0) return false;
    out[n] = 0;
    return true;
}
bool ReadExact(const char* path, uint8_t* out, size_t size) {
    const SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (f < 0) return false;
    size_t got = 0;
    while (got < size) {
        const int n = sceIoRead(f, out + got, static_cast<SceSize>(size - got > 65536 ? 65536 : size - got));
        if (n <= 0) break;
        got += static_cast<size_t>(n);
    }
    sceIoClose(f);
    return got == size;
}

// What the home screen shows now: the shell's icon0.png (length and bytes).
uint32_t CurrentBubbleSum(const char* titleId) {
    BubbleSum sum;
    char path[96];
    std::snprintf(path, sizeof path, "ur0:appmeta/%s/icon0.png", titleId);
    const long size = FileSize(path);
    Mem<uint8_t> data;
    const bool ok = size > 0 && size <= 4L * 1024 * 1024 && data.Alloc(static_cast<size_t>(size)) && ReadExact(path, data.p, static_cast<size_t>(size));
    sum.File(ok ? data.p : nullptr, ok ? size : -1);
    return sum.crc;
}

bool HeapAllows() {
    const struct mallinfo mi = mallinfo();
    const long freeBytes = static_cast<long>(_newlib_heap_size_user) - static_cast<long>(mi.uordblks);
    return freeBytes >= static_cast<long>(kMinHeapFree);
}

// A whole small file; false when it is missing, empty or larger than a picture can be.
bool ReadFile(const char* path, Mem<uint8_t>& data, size_t& size) {
    const long n = FileSize(path);
    if (n <= 0 || n > 4L * 1024 * 1024 || !data.Alloc(static_cast<size_t>(n)) || !ReadExact(path, data.p, static_cast<size_t>(n))) return false;
    size = static_cast<size_t>(n);
    return true;
}
bool Put(const char* what, const char* path, const uint8_t* data, size_t size) {
    const bool ok = ReplaceFile(path, data, size);
    if (ok) TA_LOG("[titleart] %s %s: %u bytes, ok", what, path, static_cast<unsigned>(size));
    else TA_LOG("[titleart] %s %s: FAILED (0x%08X), the old file stays", what, path, static_cast<unsigned>(g_error));
    return ok;
}
// The package's own picture into kShippedDir: from the installed package, which always holds it; else from the home screen, but only when nothing was ever
// written there (`untouched`).  True when a copy is there afterwards.
bool KeepShipped(int which, const char* titleId, bool untouched) {
    char package[96], copy[96], target[96];
    Mem<uint8_t> now, old;
    size_t nNow = 0, nOld = 0;
    Shipped(which, package, copy);
    Target(which, titleId, target);
    const bool have = ReadFile(copy, old, nOld);
    if (!ReadFile(package, now, nNow) && (!untouched || have || !ReadFile(target, now, nNow))) return have;
    if (have && nOld == nNow && std::memcmp(old.p, now.p, nNow) == 0) return true;
    return Put("copy of the shipped picture", copy, now.p, nNow);
}
bool PutBack(int which, const char* titleId) {
    char package[96], copy[96], target[96];
    Mem<uint8_t> data;
    size_t size = 0;
    Shipped(which, package, copy);
    Target(which, titleId, target);
    if (!ReadFile(copy, data, size) && !ReadFile(package, data, size)) { TA_LOG("[titleart] put back %s: no copy in %s", target, kShippedDir); return false; }
    return Put("put back", target, data.p, size);
}
// Shows the background and the gate picture that now lie in ur0:appmeta at once.
void HandOver(const char* titleId) {
    static const char page[] =   // the package's own page (port/vita/livearea) with a higher revision
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<livearea style=\"a1\" format-ver=\"01.00\" content-rev=\"90\">\n"
        "  <livearea-background>\n    <image>bg0.png</image>\n  </livearea-background>\n"
        "  <gate>\n    <startup-image>startup.png</startup-image>\n  </gate>\n</livearea>\n";
    char from[96], to[96];
    sceIoMkdir("ur0:temp", 0777);
    sceIoMkdir(kLiveDir, 0777);
    for (int which : {int(kBackground), int(kStartup)}) {
        Mem<uint8_t> data;
        size_t size = 0;
        Target(which, titleId, from);
        std::snprintf(to, sizeof to, "%s/%s", kLiveDir, which == kBackground ? "bg0.png" : "startup.png");
        if (!ReadFile(from, data, size) || !ReplaceFile(to, data.p, size)) { TA_LOG("[titleart] LiveArea not handed over: %s", to); return; }
    }
    std::snprintf(to, sizeof to, "%s/template.xml", kLiveDir);
    if (!ReplaceFile(to, reinterpret_cast<const uint8_t*>(page), sizeof page - 1)) return;
    const int load = sceSysmoduleIsLoaded(SCE_SYSMODULE_LIVEAREA) == SCE_SYSMODULE_LOADED ? 0 : sceSysmoduleLoadModule(SCE_SYSMODULE_LIVEAREA);
    const int e = load < 0 ? load : sceLiveAreaReplaceAllSync(kLiveDir, titleId, nullptr);
    TA_LOG("[titleart] LiveArea handed to the home screen: 0x%08X", static_cast<unsigned>(e));
}
bool ReadStamp(Stamp& stamp) {
    char text[96];
    return ReadSmall(kStampPath, text, sizeof text) && ParseStamp(text, stamp);
}
bool Wanted() { return kRefresh && mp5_ui_art_source() == MP5_ART_DISC && melee_cfg_int("MP5_TITLEART", 1) > 0; }

bool IsDir(const char* path) {
    SceIoStat st{};
    return sceIoGetstat(path, &st) >= 0 && SCE_S_ISDIR(st.st_mode);
}
// One picture: pixels from the art folder, 8-bit palette (the shell shows deeper PNGs as blank), then into place.
bool MakePicture(int which, const char* titleId) {
    int w, h;
    long offset;
    PictureSource(which, w, h, offset);
    const size_t n = size_t(w) * h;
    Mem<uint8_t> px, idx, png;
    Palette pal;
    size_t length = 0;
    if (!px.Alloc(n * 4) || !idx.Alloc(n) || !png.Alloc(PngBound(w, h))) return false;
    {
        const SceUID f = sceIoOpen(which == kPic0 ? kTitlePath : kLivePath, SCE_O_RDONLY, 0);
        if (f < 0) return false;
        bool ok = sceIoLseek32(f, static_cast<int>(offset), SCE_SEEK_SET) == offset;
        for (size_t got = 0; ok && got < n * 4;) {
            const int r = sceIoRead(f, px.p + got, static_cast<SceSize>(n * 4 - got > 65536 ? 65536 : n * 4 - got));
            if (r <= 0) ok = false; else got += static_cast<size_t>(r);
        }
        sceIoClose(f);
        if (!ok) return false;
    }
    for (size_t i = 0; i < n; ++i) { px[i * 3] = px[i * 4]; px[i * 3 + 1] = px[i * 4 + 1]; px[i * 3 + 2] = px[i * 4 + 2]; }
    if (!Quantize(px.p, w, h, idx.p, pal) || !EncodePng8(idx.p, w, h, pal, png.p, png.n, length)) return false;
    char target[96];
    Target(which, titleId, target);
    return Put("home-screen picture", target, png.p, length);
}

int Main(SceSize, void*) {
    char titleId[32] = "", dir[96], text[96];
    if (sceAppMgrAppParamGetString(0, 12, titleId, sizeof titleId) < 0 || !ValidTitleId(titleId)) std::snprintf(titleId, sizeof titleId, "%s", kDefaultTitleId);
    for (double upSince = -1;;) {   // one quiet second on the title screen first (people tap it away soon): the start itself needs the card and the cores
        sceKernelDelayThread(200000);
        const double now = static_cast<double>(sceKernelGetProcessTimeWide()) / 1e6;
        if (!g_titleUp.load() || g_blocked.load()) { upSince = -1; continue; }
        if (upSince < 0) upSince = now;
        if (now - upSince >= 1.0) break;
    }
    Stamp stamp;
    const bool stamped = ReadStamp(stamp);
    const bool have = FileSize(kTitlePath) == static_cast<long>(kRgbaBytes) && FileSize(kLivePath) == kLiveBytes;
    const Job job = Decide(Wanted(), have, stamp, CurrentBubbleSum(titleId));
    if (job == Job::kNone) return sceKernelExitDeleteThread(0);
    if (!HeapAllows()) { TA_LOG("[titleart] skipped, less than 12 MiB of the C heap is free"); return sceKernelExitDeleteThread(0); }
    const uint64_t t0 = sceKernelGetProcessTimeWide();
    int written = 0, wanted = 0;
    bool packed = true;   // the package can be read: what it ships can always be put back, so the copies can wait
    for (int which = 0; which < kPictureCount; ++which) {
        char package[96], copy[96];
        Shipped(which, package, copy);
        packed = packed && FileSize(package) > 0;
    }
    sceIoMkdir(kShippedDir, 0777);
    if (job == Job::kWrite && !packed) {   // all four copies first: a half-kept set could not be put back
        for (int which = 0; which < kPictureCount; ++which)
            if (!KeepShipped(which, titleId, !stamped)) { TA_LOG("[titleart] the shipped pictures could not be copied: the home screen is left alone"); return sceKernelExitDeleteThread(0); }
    }
    for (int which : {int(kBackground), int(kStartup), int(kIcon), int(kPic0)}) {   // the LiveArea first: a player may close the game any moment
        std::snprintf(dir, sizeof dir, which == kPic0 || which == kIcon ? "ur0:appmeta/%s" : "ur0:appmeta/%s/livearea/contents", titleId);
        if (!IsDir(dir)) continue;   // not made here: a folder of ours would hold a LiveArea without its template
        ++wanted;
        written += job == Job::kWrite ? MakePicture(which, titleId) : PutBack(which, titleId);
        if (which == kStartup && written > 0) HandOver(titleId);
    }
    if (job == Job::kWrite && packed)
        for (int which = 0; which < kPictureCount; ++which) (void)KeepShipped(which, titleId, false);
    if (job == Job::kPutBack) {
        if (written == wanted) sceIoRemove(kStampPath);   // else tried again at the next start
        TA_LOG("[titleart] %d of %d shipped home-screen pictures put back", written, wanted);
        return sceKernelExitDeleteThread(0);
    }
    // Written or refused, it is noted either way: a console that does not allow it is not asked again at every start.
    stamp.picture = kPictureVersion;
    stamp.sum = CurrentBubbleSum(titleId);
    const int length = FormatStamp(stamp, text, sizeof text);
    if (length > 0) ReplaceFile(kStampPath, reinterpret_cast<const uint8_t*>(text), static_cast<size_t>(length));
    TA_LOG("[titleart] %d of %d home-screen pictures written (ID %s) in %u ms", written, wanted, titleId, static_cast<unsigned>((sceKernelGetProcessTimeWide() - t0) / 1000u));
    return sceKernelExitDeleteThread(0);
}

// ---- the backdrop cache: two slots, so a pointer handed out stays valid until the capture after next
std::mutex g_backdropLock;
uint8_t* g_slot[2] = {nullptr, nullptr};
int g_current = -1;
unsigned g_loadedGeneration = ~0u;
}  // namespace

extern "C" void mp5_titleart_start(void) {
    if (g_started.exchange(1)) return;
    if (!Wanted()) {
        Stamp stamp;
        if (!ReadStamp(stamp)) { TA_LOG("[titleart] off: the shipped home-screen pictures stay"); return; }   // with a stamp the worker puts them back
    }
    const SceUID thread = sceKernelCreateThread("mp5_titleart", Main, 0xBF, 64 * 1024, 0, 0x70000, nullptr);   // lowest user priority: runs when a core is idle
    if (thread < 0) return;
    if (sceKernelStartThread(thread, 0, nullptr) < 0) sceKernelDeleteThread(thread);
}
extern "C" void mp5_titleart_scene(int scene_kind) {
    g_titleUp.store(scene_kind == MP5_TITLEART_SCENE_TITLE ? 1 : 0);
    if (scene_kind == MP5_TITLEART_SCENE_TITLE) mp5_titleart_start();
}
extern "C" void mp5_titleart_set_blocked(int blocked) { g_blocked.store(blocked != 0); }
extern "C" int mp5_titleart_ready(void) { return FileSize(kTitlePath) == static_cast<long>(kRgbaBytes) && FileSize(kLivePath) == kLiveBytes; }

// 1: the console's splash (pic0) is the disc's title picture, so the first picture of the game is that one too; 0: it is ours, and ours comes first.
extern "C" int mp5_titleart_on_home_screen(void) {
    Stamp stamp;
    return Wanted() && ReadStamp(stamp) && stamp.picture == kPictureVersion;
}
extern "C" unsigned int* mp5_titleart_load_title(void) {
    if (FileSize(kTitlePath) != static_cast<long>(kRgbaBytes)) return nullptr;
    auto* px = static_cast<unsigned int*>(std::malloc(kRgbaBytes));
    if (px && !ReadExact(kTitlePath, reinterpret_cast<uint8_t*>(px), kRgbaBytes)) { std::free(px); px = nullptr; }
    return px;
}
// The message window of the last disc: every start has the game's look from its first picture on, also the message that the disc is missing.
extern "C" void mp5_titleart_load_win(void) {
    if (mp5_ui_art_source() != MP5_ART_DISC || bootui_has_disc_look()) return;
    const long size = FileSize(kWinPath);
    Mem<uint8_t> data;
    if (size < 1024 || size > 256 * 1024 || !data.Alloc(static_cast<size_t>(size)) || !ReadExact(kWinPath, data.p, static_cast<size_t>(size))) return;
    if (!bootui_set_disc_win(data.p, static_cast<uint32_t>(size))) sceIoRemove(kWinPath);   // damaged: read from the disc again
}
extern "C" void mp5_titleart_save_win(const unsigned char* data, unsigned size) {
    sceIoMkdir(kArtDir, 0777);
    (void)ReplaceFile(kWinPath, data, size);
}
extern "C" int mp5_titleart_save(const unsigned int* title, const unsigned int* live) {
    sceIoMkdir(kArtDir, 0777);
    const bool ok = ReplaceFile(kLivePath, reinterpret_cast<const uint8_t*>(live), kLiveBytes) && ReplaceFile(kTitlePath, reinterpret_cast<const uint8_t*>(title), kRgbaBytes);
    if (ok) g_generation.fetch_add(1);
    return ok;
}

extern "C" const uint8_t* mp5_titleart_backdrop(int* width, int* height) {
    std::lock_guard<std::mutex> lock(g_backdropLock);
    const unsigned generation = g_generation.load();
    if (g_current < 0 || g_loadedGeneration != generation) {
        unsigned int* title = mp5_titleart_load_title();
        if (!title) return g_current >= 0 ? g_slot[g_current] : nullptr;
        const int next = g_current < 0 ? 0 : 1 - g_current;
        uint8_t* fresh = static_cast<uint8_t*>(std::malloc(kBackdropBytes));
        if (!fresh) { std::free(title); return g_current >= 0 ? g_slot[g_current] : nullptr; }
        BuildBackdrop(reinterpret_cast<const uint8_t*>(title), fresh);
        std::free(title);
        std::free(g_slot[next]);
        g_slot[next] = fresh;
        g_current = next;
        g_loadedGeneration = generation;
    }
    if (width) *width = kBackdropW;
    if (height) *height = kBackdropH;
    return g_slot[g_current];
}


extern "C" unsigned mp5_titleart_backdrop_dim(unsigned screen_row) { return BackdropDim(screen_row); }
