// SPDX-License-Identifier: GPL-3.0-or-later
// Host test of the home-screen picture worker: the real boot_titleart.cpp on a folder that stands for the console's card.  Run by titleart_test.sh, once as
// a test build and once as a player build.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <malloc.h>
#include <map>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
static std::string g_root, g_log, g_fail_on;
static int g_generic, g_writes;
static std::string Real(const char* p) { std::string s = p; const size_t c = s.find(':'); return g_root + "/" + s.substr(0, c) + "/" + s.substr(c + 1); }
// ---- the few console calls it uses
using SceUID = int; using SceSize = unsigned;
struct SceIoStat { int st_mode; long long st_size; };
#define SCE_S_ISREG(m) ((m) == 1)
#define SCE_S_ISDIR(m) ((m) == 2)
enum { SCE_O_RDONLY = 0, SCE_O_WRONLY = 1, SCE_O_CREAT = 2, SCE_O_TRUNC = 4, SCE_SEEK_SET = 0 };
static int sceIoGetstat(const char* p, SceIoStat* s) { struct stat t; if (stat(Real(p).c_str(), &t)) return -1; s->st_mode = S_ISDIR(t.st_mode) ? 2 : 1; s->st_size = t.st_size; return 0; }
static int sceIoOpen(const char* p, int f, int) {
    if (f && std::strncmp(p, "ux0:data/mp4/", 13) && std::strncmp(p, "ur0:appmeta/MP4V00001/", 22) && std::strncmp(p, "ur0:temp/mp4_live/", 18)) { std::printf("WRITE OUTSIDE: %s\n", p); std::abort(); }
    if (f && !g_fail_on.empty() && std::strstr(p, g_fail_on.c_str())) return int(0x8001001Cu);   // card full
    if (f && !std::strncmp(p, "ur0:appmeta", 11)) ++g_writes;
    return open(Real(p).c_str(), f ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY, 0666);
}
static int sceIoClose(int f) { return close(f); }
static int sceIoRead(int f, void* b, unsigned n) { return int(read(f, b, n)); }
static int sceIoWrite(int f, const void* b, unsigned n) { return int(write(f, b, n)); }
static int sceIoLseek32(int f, int o, int) { return int(lseek(f, o, SEEK_SET)); }
static int sceIoRemove(const char* p) { return unlink(Real(p).c_str()); }
static int sceIoRename(const char* a, const char* b) { if (!access(Real(b).c_str(), F_OK)) return -17; return rename(Real(a).c_str(), Real(b).c_str()); }   // like the console: no replacing
static int sceIoMkdir(const char* p, int) { return mkdir(Real(p).c_str(), 0777); }
static unsigned long long g_t; static unsigned long long sceKernelGetProcessTimeWide() { return g_t; }
static void sceKernelDelayThread(unsigned us) { g_t += us; }
static int sceKernelExitDeleteThread(int r) { return r; }
static int (*g_main)(SceSize, void*);
static int sceKernelCreateThread(const char*, int (*m)(SceSize, void*), int, int, int, int, void*) { g_main = m; return 1; }
static int sceKernelStartThread(int, int, void*) { return 0; }
static int sceKernelDeleteThread(int) { return 0; }
static int sceAppMgrAppParamGetString(int, int, char* o, unsigned n) { std::snprintf(o, n, "MP4V00001"); return 0; }
enum { SCE_SYSMODULE_LIVEAREA = 1, SCE_SYSMODULE_LOADED = 0 };
static int g_handed; static int sceSysmoduleIsLoaded(int) { return -1; } static int sceSysmoduleLoadModule(int) { return 0; }
static int sceLiveAreaReplaceAllSync(const char* dir, const char* id, const void*) {
    for (const char* n : {"template.xml", "bg0.png", "startup.png"}) if (access((Real(dir) + "/" + n).c_str(), F_OK) || std::strcmp(id, "MP4V00001")) std::abort();
    ++g_handed; return 0;
}
#include "ui/boot_titleart.cpp"
extern "C" { unsigned _newlib_heap_size_user = 512u << 20; int melee_cfg_int(const char*, int d) { return d; } int mp5_ui_art_source(void) { return g_generic ? MP5_ART_GENERIC : MP5_ART_DISC; }
int bootui_has_disc_look(void) { return 0; } int bootui_set_disc_win(const uint8_t*, uint32_t) { return 1; }
void melee_vita_log_info(const char* f, ...) { char b[400]; va_list a; va_start(a, f); std::vsnprintf(b, sizeof b, f, a); va_end(a); g_log += b; g_log += "\n"; } }

static int g_bad;
#define CHECK(c) do { if (!(c)) { ++g_bad; std::printf("FAIL line %d: %s\n%s", __LINE__, #c, g_log.c_str()); } } while (0)
static std::string Get(const char* p) { std::string s; if (FILE* f = std::fopen(Real(p).c_str(), "rb")) { char b[4096]; size_t n; while ((n = std::fread(b, 1, sizeof b, f)) > 0) s.append(b, n); std::fclose(f); } return s; }
static void Set(const char* p, const std::string& v) { FILE* f = std::fopen(Real(p).c_str(), "wb"); std::fwrite(v.data(), 1, v.size(), f); std::fclose(f); }
static int Lines(const char* what) { int n = 0; for (size_t i = 0; (i = g_log.find(what, i)) != std::string::npos; ++i) ++n; return n; }
static void Start(bool generic) {   // one start of the game, up to the title screen
    g_generic = generic; g_log.clear(); g_writes = 0; g_started = 0; g_main = nullptr;
    mp5_titleart_scene(MP5_TITLEART_SCENE_TITLE);
    if (g_main) g_main(0, nullptr);
}
static const char* const kShell[4] = {"ur0:appmeta/MP4V00001/pic0.png", "ur0:appmeta/MP4V00001/livearea/contents/bg0.png", "ur0:appmeta/MP4V00001/livearea/contents/startup.png", "ur0:appmeta/MP4V00001/icon0.png"};
static const char* const kPack[4] = {"app0:sce_sys/pic0.png", "app0:sce_sys/livearea/contents/bg0.png", "app0:sce_sys/livearea/contents/startup.png", "app0:sce_sys/icon0.png"};
static void Install(const char* tag, bool package) { for (int i = 0; i < 4; ++i) { const std::string v = std::string("shipped ") + tag + char('0' + i); Set(kShell[i], v); if (package) Set(kPack[i], v); else unlink(Real(kPack[i]).c_str()); } }
static bool ShellHas(const char* tag) { for (int i = 0; i < 4; ++i) if (Get(kShell[i]) != std::string("shipped ") + tag + char('0' + i)) return false; return true; }
static bool ShellHasOurs() { for (const char* p : kShell) if (Get(p).compare(0, 4, "\x89PNG")) return false; return true; }

int main(int, char** argv) {
    g_root = argv[1];
    if (std::system(("rm -rf '" + g_root + "'/* && cd '" + g_root + "' && mkdir -p ur0/appmeta/MP4V00001/livearea/contents app0/sce_sys/livearea/contents ux0/data/mp4").c_str())) return 1;
    std::vector<unsigned> title(960 * 544), live(size_t(kLiveBytes) / 4);
    for (size_t i = 0; i < title.size(); ++i) title[i] = 0xFF000000u | unsigned(i * 2654435761u >> 9);
    for (size_t i = 0; i < live.size(); ++i) live[i] = 0xFF000000u | unsigned(i / 7 * 40503u);
    Install("one", true);
    Start(false); CHECK(ShellHas("one") && g_writes == 0);                       // no disc read yet
    CHECK(mp5_titleart_save(title.data(), live.data()) == 1 && mp5_titleart_ready());
    Start(false);
    CHECK(ShellHasOurs() && Lines("copy of the shipped picture") == 4 && Lines("home-screen picture ur0") == 4 && Lines(", ok") == 8 && g_handed == 1 && mp5_titleart_on_home_screen());
    CHECK(Get("ux0:data/mp4/art/shipped/icon0.png") == "shipped one3" && Get("ux0:data/mp4/art/shipped/bg0.png") == "shipped one1");
    Start(false); CHECK(g_writes == 0 && ShellHasOurs());                        // nothing to do
    Start(true); CHECK(ShellHas("one") && Lines("put back ur0") == 4 && !mp5_titleart_on_home_screen());
    Start(true); CHECK(g_writes == 0 && ShellHas("one"));
    Start(false); CHECK(ShellHasOurs());
    Install("two", true); Start(false); CHECK(ShellHasOurs());                   // an update: ours again, the copies follow the package
    CHECK(Get("ux0:data/mp4/art/shipped/pic0.png") == "shipped two0");
    Start(true); CHECK(ShellHas("two"));
    unlink(Real(kShell[3]).c_str()); Start(false); CHECK(ShellHasOurs());        // a lost icon is made again
    g_fail_on = "icon0.png.tmp"; Install("three", true); Start(false); g_fail_on.clear(); CHECK(Get(kShell[3]) == "shipped three3" && Lines("FAILED") >= 1);
    // a console that hides the package: the first copy comes from the home screen, later ones never (ours are there)
    if (std::system(("rm -rf '" + g_root + "/ux0/data/mp4/art/shipped' '" + g_root + "/ux0/data/mp4/art/title.ver'").c_str())) return 1;
    Install("four", false); g_fail_on = "shipped/startup"; Start(false); CHECK(ShellHas("four") && Lines("FAILED (0x8001001C)") == 1); g_fail_on.clear();   // no copy, no change
    Start(false); CHECK(ShellHasOurs() && Get("ux0:data/mp4/art/shipped/icon0.png") == "shipped four3");
    unlink(Real(kShell[3]).c_str()); Start(false); CHECK(Get("ux0:data/mp4/art/shipped/pic0.png") == "shipped four0");
    Start(true); CHECK(ShellHas("four"));
    std::printf("titleart_test: %s\n", g_bad ? "FAILED" : "PASS");
    return g_bad != 0;
}
