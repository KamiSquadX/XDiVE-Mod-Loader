// X DiVE Mod Loader: launcher UI (SDL3 + Dear ImGui), styled after the recomp-ui launcher.
// Lists the Tangerine mods in <chosen folder>/XDiVEModLoader/mods, lets the player enable them, and starts
// X DiVE Offline with the selected mods through the root worker (libxdtool.so).
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_opengles2.h>
#include <dirent.h>
#include <dlfcn.h>
#include <jni.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "../../loader/json.h"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl3.h"
#include "imgui.h"
#include "imgui_internal.h"

#ifndef XD_VERSION
#define XD_VERSION "0.0.9alpha"
#endif

// ---------------------------------------------------------------- theme (recomp-ui default)
static ImVec4 rgb(float r, float g, float b, float a = 1) { return ImVec4(r, g, b, a); }
static const ImVec4 C_BG = rgb(0.043f, 0.055f, 0.086f), C_PANEL = rgb(0.078f, 0.102f, 0.157f), C_PANEL_H = rgb(0.125f, 0.165f, 0.243f), C_CONTROL = rgb(0.102f, 0.133f, 0.196f),
    C_BORDER = rgb(0.169f, 0.208f, 0.290f), C_ACCENT = rgb(0.604f, 0.361f, 1.0f), C_ACCENT_DIM = rgb(0.431f, 0.247f, 0.812f), C_TEXT = rgb(0.925f, 0.933f, 0.965f),
    C_MUTED = rgb(0.529f, 0.565f, 0.659f), C_OK = rgb(0.32f, 0.85f, 0.55f), C_WARN = rgb(1.0f, 0.72f, 0.30f), C_BAD = rgb(1.0f, 0.40f, 0.42f), C_GLOW = rgb(0.35f, 0.85f, 0.95f), C_BUNDLED = rgb(0.40f, 0.78f, 1.0f);   // C_BUNDLED: checkmarks of bundled mods
static float g_scale = 1;
static float px(float v) { return v * g_scale; }
static ImFont *g_font, *g_bold, *g_big;

static void applyTheme() {
    ImGuiStyle& s = ImGui::GetStyle(); s = ImGuiStyle(); s.WindowRounding = 0; s.ChildRounding = px(12); s.FrameRounding = px(6); s.GrabRounding = px(6); s.PopupRounding = px(10); s.ScrollbarRounding = px(6);
    s.FramePadding = ImVec2(px(12), px(8)); s.ItemSpacing = ImVec2(px(10), px(10)); s.WindowPadding = ImVec2(px(24), px(20)); s.ScrollbarSize = px(12); s.ChildBorderSize = 1; s.FrameBorderSize = 1;
    ImVec4* c = s.Colors; c[ImGuiCol_WindowBg] = C_BG; c[ImGuiCol_ChildBg] = C_PANEL; c[ImGuiCol_PopupBg] = C_PANEL; c[ImGuiCol_Border] = C_BORDER; c[ImGuiCol_Text] = C_TEXT; c[ImGuiCol_TextDisabled] = C_MUTED;
    c[ImGuiCol_FrameBg] = C_CONTROL; c[ImGuiCol_FrameBgHovered] = C_PANEL_H; c[ImGuiCol_FrameBgActive] = C_PANEL_H; c[ImGuiCol_Button] = C_CONTROL; c[ImGuiCol_ButtonHovered] = C_PANEL_H; c[ImGuiCol_ButtonActive] = C_ACCENT_DIM;
    c[ImGuiCol_Header] = C_PANEL_H; c[ImGuiCol_HeaderHovered] = C_PANEL_H; c[ImGuiCol_HeaderActive] = C_ACCENT_DIM; c[ImGuiCol_CheckMark] = C_ACCENT; c[ImGuiCol_ScrollbarBg] = rgb(0, 0, 0, 0); c[ImGuiCol_ScrollbarGrab] = C_BORDER;
    c[ImGuiCol_NavCursor] = C_GLOW; c[ImGuiCol_Separator] = C_BORDER; c[ImGuiCol_ModalWindowDimBg] = rgb(0, 0, 0, 0.6f); c[ImGuiCol_SliderGrab] = C_ACCENT; c[ImGuiCol_SliderGrabActive] = C_ACCENT_DIM;
}

// ---------------------------------------------------------------- root worker
static std::string g_libDir;   // this app's native library folder (holds libxdtool.so, libxdmod.so, libxdboot.so)
static std::string g_dataDir;  // this app's private folder (settings)
static std::string shellQuote(const std::string& s) { std::string o = "'"; for (char c : s) { if (c == '\'') o += "'\\''"; else o += c; } return o + "'"; }
// One root shell for the whole session: the player is asked for root once, and root managers show one notice, not one per click.
static std::mutex g_suMx; static pid_t g_suPid = 0; static FILE *g_suIn, *g_suOut;
static void suClose() { if (g_suIn) fclose(g_suIn); if (g_suOut) fclose(g_suOut); g_suIn = g_suOut = nullptr; if (g_suPid) { kill(g_suPid, SIGKILL); waitpid(g_suPid, nullptr, 0); } g_suPid = 0; }
static bool suOpen() {
    int a[2], b[2]; if (pipe(a) || pipe(b)) return false; pid_t p = fork(); if (p < 0) return false;
    if (p == 0) { dup2(a[0], 0); dup2(b[1], 1); dup2(b[1], 2); for (int fd = 3; fd < 1024; fd++) close(fd); execlp("su", "su", (char*)nullptr);
        // root apps that do not put su on the PATH (newer Magisk keeps it in /debug_ramdisk; KernelSU, APatch)
        for (const char* d : {"/system/bin/su", "/system/xbin/su", "/debug_ramdisk/su", "/sbin/su", "/data/adb/ksu/bin/su", "/data/adb/ap/bin/su", "/system_ext/bin/su", "/product/bin/su", "/vendor/bin/su", "/su/bin/su"}) execl(d, "su", (char*)nullptr);
        _exit(127); }
    close(a[0]); close(b[1]); g_suPid = p; g_suIn = fdopen(a[1], "w"); g_suOut = fdopen(b[0], "r"); return g_suIn && g_suOut;
}
static bool runRoot(const std::string& args, const std::function<void(const std::string&)>& line) {
    std::lock_guard<std::mutex> lk(g_suMx);
    for (int attempt = 0; attempt < 2; attempt++) {
        if (!g_suPid && !suOpen()) { suClose(); return false; }
        std::string cmd = shellQuote(g_libDir + "/libxdtool.so") + " " + args + " </dev/null 2>&1; __r=$?; echo; echo __XDEND__$__r\n";
        if (fputs(cmd.c_str(), g_suIn) < 0 || fflush(g_suIn)) { suClose(); continue; }
        char b[4096]; std::string acc; bool any = false;
        while (fgets(b, sizeof b, g_suOut)) { acc = b; while (!acc.empty() && (acc.back() == '\n' || acc.back() == '\r')) acc.pop_back(); any = true;
            if (!acc.compare(0, 9, "__XDEND__")) return atoi(acc.c_str() + 9) == 0; if (!acc.empty()) line(acc); }
        suClose(); if (any) { line("root shell closed"); return false; }   // a refused root request ends the shell at once: try once more
    }
    return false;
}

// The worker run as this app (no root): needs All files access. Used for everything except START.
static bool runTool(const std::string& args, const std::function<void(const std::string&)>& line) {
    std::string cmd = shellQuote(g_libDir + "/libxdtool.so") + " " + args + " </dev/null 2>&1";
    FILE* p = popen(cmd.c_str(), "r"); if (!p) return false; char b[4096]; std::string acc;
    while (fgets(b, sizeof b, p)) { acc = b; while (!acc.empty() && (acc.back() == '\n' || acc.back() == '\r')) acc.pop_back(); line(acc); }
    return pclose(p) == 0;
}
// Java helpers in LoaderActivity (main thread only)
static bool javaCall(const char* name, bool wantBool) {
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv(); jobject act = (jobject)SDL_GetAndroidActivity(); if (!env || !act) return false;
    jclass c = env->GetObjectClass(act); jmethodID m = env->GetMethodID(c, name, wantBool ? "()Z" : "()V"); bool r = false;
    if (m) { if (wantBool) r = env->CallBooleanMethod(act, m); else env->CallVoidMethod(act, m); }
    if (env->ExceptionCheck()) env->ExceptionClear(); env->DeleteLocalRef(c); env->DeleteLocalRef(act); return r;
}
static int javaInt(const char* name) {
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv(); jobject act = (jobject)SDL_GetAndroidActivity(); if (!env || !act) return 0;
    jclass c = env->GetObjectClass(act); jmethodID m = env->GetMethodID(c, name, "()I"); int r = m ? env->CallIntMethod(act, m) : 0;
    if (env->ExceptionCheck()) { env->ExceptionClear(); r = 0; } env->DeleteLocalRef(c); env->DeleteLocalRef(act); return r;
}
static int g_maxHz = 0;   // the screen's highest refresh rate
static bool g_filesOk = false, g_hasSu = false;
static bool findSu() {   // a hint only: Magisk's su folder can be hidden from apps, so Automatic START also just asks su
    for (const char* d : {"/system/bin/su", "/system/xbin/su", "/sbin/su", "/debug_ramdisk/su", "/su/bin/su", "/system_ext/bin/su", "/vendor/bin/su", "/data/adb/ksu/bin/su", "/data/adb/ap/bin/su", "/product/bin/su"}) { struct stat st; if (stat(d, &st) == 0) return true; }
    if (const char* path = getenv("PATH")) { std::string p = path; size_t a = 0; while (a <= p.size()) { size_t e = p.find(':', a); if (e == std::string::npos) e = p.size(); if (e > a && access((p.substr(a, e - a) + "/su").c_str(), X_OK) == 0) return true; a = e + 1; } }
    return false; }

// ---------------------------------------------------------------- state
struct Mod { std::string id, name, author, version, desc, group; bool code = false, converted = false, on = false, bundled = false, apk = false; };   // apk: from apkmods/ (made for Android)
static std::vector<Mod> g_mods; static std::mutex g_mx; static std::atomic<bool> g_busy{false}, g_scanning{false};
static std::string g_rootState = "Reading the mods folder...";  static bool g_rootOk = false;
enum View { DASH, MODS, SETTINGS, PICK, ONLINE }; static View g_view = DASH; static int g_sel = 0; static char g_search[128];
struct RunState { std::vector<std::string> log; std::string step, scriptOut; int prog = 0, total = 0; bool done = false, ok = false, show = false, finished = false, script = false, scriptRan = false; std::vector<std::string> problems, notes; std::vector<std::pair<std::string, std::string>> missing; } g_run;   // missing: switched-off mods the saves need (id, name)
static bool g_allowMissing = false; static int g_after = 0;   // g_after: 1 turn the missing mods on and START, 2 START anyway
struct Settings { bool saveProtection = false, closeAfterStart = false, verboseLog = false, unlockFps = true, importSaves = false; std::string root, steamId; std::set<std::string> importSlots, bundledSeen; int startMethod = 0; bool groupBySubfolder = true; std::string netName, lobbyServer, lastDirectIp; bool hostModsSave = false; std::set<std::string> hostMods; } g_set;   // bundledSeen: bundled mods already offered (new ones start enabled)   // startMethod: 0 auto, 1 root app (su), 2 Run script as root (Thor settings)   // root: the XDiVEModLoader folder (Android path)
static std::string jsonStr(const std::string& s) { std::string o = "\""; for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; } return o + "\""; }
static std::string pretty(const std::string& p) {   // as the player knows it from a file manager
    if (p.compare(0, 19, "/storage/emulated/0") == 0) return "Internal storage" + p.substr(19);
    if (p.compare(0, 9, "/storage/") == 0) { std::string r = p.substr(9); size_t s = r.find('/'); return "SD card" + (s == std::string::npos ? std::string() : r.substr(s)); }
    return p; }

static std::set<std::string> g_savedOn;   // enabled ids from settings.json, kept until the mod list is read
static std::string settingsPath() { return g_dataDir + "/settings.json"; }
static void saveSettings() {
    std::set<std::string> on; if (g_mods.empty()) on = g_savedOn; else for (auto& m : g_mods) if (m.on) on.insert(m.id);
    std::string s = "{\"enabled\":["; bool f = true; for (auto& id : on) { s += (f ? "" : ",") + jsonStr(id); f = false; }
    s += "],\"saveProtection\":" + std::string(g_set.saveProtection ? "true" : "false") + ",\"closeAfterStart\":" + (g_set.closeAfterStart ? "true" : "false") + ",\"verboseLog\":" + (g_set.verboseLog ? "true" : "false") + ",\"root\":" + jsonStr(g_set.root) + ",\"startMethod\":" + std::to_string(g_set.startMethod) + ",\"startV\":2" + ",\"fpsOff\":" + (g_set.unlockFps ? "false" : "true") + ",\"groupOff\":" + (g_set.groupBySubfolder ? "false" : "true") + ",\"importSaves\":" + (g_set.importSaves ? "true" : "false") + ",\"steamId\":" + jsonStr(g_set.steamId) + ",\"importSlots\":[";
    { bool f2 = true; for (auto& sl : g_set.importSlots) { s += (f2 ? "" : ",") + jsonStr(sl); f2 = false; } } s += "],\"bundledSeen\":[";
    { bool f2 = true; for (auto& b : g_set.bundledSeen) { s += (f2 ? "" : ",") + jsonStr(b); f2 = false; } } s += "]";
    s += ",\"netName\":" + jsonStr(g_set.netName) + ",\"lobbyServer\":" + jsonStr(g_set.lobbyServer) + ",\"lastDirectIp\":" + jsonStr(g_set.lastDirectIp) + ",\"hostModsSave\":" + (g_set.hostModsSave ? "true" : "false") + ",\"hostMods\":[";
    { bool f2 = true; for (auto& b : g_set.hostMods) { s += (f2 ? "" : ",") + jsonStr(b); f2 = false; } } s += "]}";
    FILE* fp = fopen(settingsPath().c_str(), "w"); if (fp) { fputs(s.c_str(), fp); fclose(fp); }
    // a copy in the loader folder: uninstalling the app removes its private files only, so a reinstall gets the choices back from here
    if (!g_set.root.empty()) { FILE* f2 = fopen((g_set.root + "/loader-settings.json").c_str(), "w"); if (f2) { fputs(s.c_str(), f2); fclose(f2); } }
}
static std::set<std::string> loadSettings(const std::string& path = std::string()) {
    std::set<std::string> on; FILE* fp = fopen((path.empty() ? settingsPath() : path).c_str(), "r"); if (!fp) return on; std::string s; char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, fp)) > 0) s.append(b, n); fclose(fp);
    json::V v; if (!json::parse(s, v)) return on; for (auto& e : v["enabled"].a) on.insert(e.str()); g_savedOn = on;
    g_set.saveProtection = v["saveProtection"].b; g_set.closeAfterStart = v["closeAfterStart"].b; g_set.verboseLog = v["verboseLog"].b; g_set.root = v["root"].str(); g_set.startMethod = v["startV"].num() >= 2 ? (int)v["startMethod"].num() : 0; g_set.unlockFps = !v["fpsOff"].b; g_set.groupBySubfolder = !v["groupOff"].b; g_set.importSaves = v["importSaves"].b; g_set.steamId = v["steamId"].str(); g_set.importSlots.clear(); for (auto& e : v["importSlots"].a) g_set.importSlots.insert(e.str()); g_set.bundledSeen.clear(); for (auto& e : v["bundledSeen"].a) g_set.bundledSeen.insert(e.str());
    g_set.netName = v["netName"].str(); g_set.lobbyServer = v["lobbyServer"].str(); g_set.lastDirectIp = v["lastDirectIp"].str(); g_set.hostModsSave = v["hostModsSave"].b; g_set.hostMods.clear(); for (auto& e : v["hostMods"].a) g_set.hostMods.insert(e.str()); return on;
}
// ---------------------------------------------------------------- bundled collabs
static bool writeText(const std::string& p, const std::string& t); static bool readAll(const std::string& p, std::string& t);
// assets/bundled/list.txt: "<collab> <md5>" per collab, <collab>.tar beside it. Each is unpacked to <root>/cache/bundled/<collab>/
// when that folder's .bundle stamp differs (first launch, or an app update that changed it).
static void mkdirsP(const std::string& d) { for (size_t i = 1; i <= d.size(); i++) if (i == d.size() || d[i] == '/') mkdir(d.substr(0, i).c_str(), 0775); }
static void removeAll(const std::string& p) { struct stat st; if (lstat(p.c_str(), &st) != 0) return;
    if (S_ISDIR(st.st_mode)) { if (DIR* d = opendir(p.c_str())) { while (dirent* e = readdir(d)) { std::string n = e->d_name; if (n != "." && n != "..") removeAll(p + "/" + n); } closedir(d); } rmdir(p.c_str()); } else unlink(p.c_str()); }
static bool untar(const char* asset, const std::string& to) {
    SDL_IOStream* io = SDL_IOFromFile(asset, "rb"); if (!io) return false; bool ok = true; char h[512]; std::vector<char> buf(1 << 16);
    while (SDL_ReadIO(io, h, 512) == 512) {
        if (!h[0]) break; std::string name(h, strnlen(h, 100)), prefix(h + 345, strnlen(h + 345, 155)); if (!prefix.empty()) name = prefix + "/" + name;
        unsigned long long size = strtoull(std::string(h + 124, 12).c_str(), nullptr, 8); char type = h[156]; unsigned long long pad = (512 - size % 512) % 512;
        if (name.find("..") != std::string::npos) { ok = false; break; }
        std::string path = to + "/" + name;
        if (type == '5') { mkdirsP(path); continue; }
        FILE* f = nullptr; if (type == '0' || type == 0) { mkdirsP(path.substr(0, path.rfind('/'))); f = fopen(path.c_str(), "wb"); if (!f) ok = false; }
        for (unsigned long long left = size + pad; left > 0;) { size_t n = SDL_ReadIO(io, buf.data(), (size_t)std::min<unsigned long long>(left, buf.size())); if (!n) { ok = false; break; }
            if (f) { size_t data = (size_t)std::min<unsigned long long>(n, left > pad ? left - pad : 0); fwrite(buf.data(), 1, data, f); } left -= n; }
        if (f) fclose(f); if (!ok) break; }
    SDL_CloseIO(io); return ok; }
static void unpackBundled(const std::string& root) {
    size_t n = 0; char* list = (char*)SDL_LoadFile("bundled/list.txt", &n); std::string l = list ? std::string(list, n) : std::string(); if (list) SDL_free(list);
    // collabs this app no longer ships (or none at all): their unpacked copies go
    if (DIR* d = opendir((root + "/cache/bundled").c_str())) { std::vector<std::string> gone; while (dirent* e = readdir(d)) { std::string id = e->d_name; if (id[0] != '.' && l.find(id + " ") == std::string::npos) gone.push_back(id); } closedir(d);
        for (auto& id : gone) removeAll(root + "/cache/bundled/" + id); }
    for (size_t a = 0; a < l.size();) { size_t e = l.find('\n', a); if (e == std::string::npos) e = l.size(); std::string line = l.substr(a, e - a); a = e + 1;
        size_t sp = line.find(' '); if (sp == std::string::npos) continue; std::string id = line.substr(0, sp), md5 = line.substr(sp + 1);
        std::string dir = root + "/cache/bundled/" + id, stamp; readAll(dir + "/.bundle", stamp); if (stamp == md5) continue;
        { std::lock_guard<std::mutex> lk(g_mx); g_rootState = "Setting up the bundled mods (first launch, this takes a moment)..."; }
        removeAll(dir); mkdirsP(root + "/cache/bundled");
        if (untar(("bundled/" + id + ".tar").c_str(), root + "/cache/bundled") && writeText(dir + "/.bundle", md5)) continue;
        std::lock_guard<std::mutex> lk(g_mx); g_rootState = "The bundled mods could not be set up in " + pretty(root) + "/cache/bundled. Check free space, then tap Rescan."; }
}
// assets/online/list.txt: "<pack> <md5>" per pack the app adds to online starts (the online game's title screen, main
// menu and music), <pack>.tar beside it, unpacked to <root>/cache/online/<pack>/ the same way. Not shown as mods.
static void unpackOnline(const std::string& root) {
    size_t n = 0; char* list = (char*)SDL_LoadFile("online/list.txt", &n); std::string l = list ? std::string(list, n) : std::string(); if (list) SDL_free(list);
    for (size_t a = 0; a < l.size();) { size_t e = l.find('\n', a); if (e == std::string::npos) e = l.size(); std::string line = l.substr(a, e - a); a = e + 1;
        size_t sp = line.find(' '); if (sp == std::string::npos) continue; std::string id = line.substr(0, sp), md5 = line.substr(sp + 1);
        std::string dir = root + "/cache/online/" + id, stamp; readAll(dir + "/.bundle", stamp); if (stamp == md5) continue;
        { std::lock_guard<std::mutex> lk(g_mx); g_rootState = "Setting up X DiVE Online (first launch, this takes a moment)..."; }
        removeAll(dir); mkdirsP(root + "/cache/online");
        if (untar(("online/" + id + ".tar").c_str(), root + "/cache/online") && writeText(dir + "/.bundle", md5)) continue;
        std::lock_guard<std::mutex> lk(g_mx); g_rootState = "X DiVE Online's files could not be set up in " + pretty(root) + "/cache/online. Check free space, then tap Rescan."; }
}
static std::vector<std::string> onlinePacks(const std::string& root) {   // the unpacked packs, as START list ids ("~<pack>")
    std::vector<std::string> r; size_t n = 0; char* list = (char*)SDL_LoadFile("online/list.txt", &n); std::string l = list ? std::string(list, n) : std::string(); if (list) SDL_free(list);
    for (size_t a = 0; a < l.size();) { size_t e = l.find('\n', a); if (e == std::string::npos) e = l.size(); std::string line = l.substr(a, e - a); a = e + 1;
        size_t sp = line.find(' '); struct stat st; if (sp != std::string::npos && stat((root + "/cache/online/" + line.substr(0, sp) + "/.bundle").c_str(), &st) == 0) r.push_back("~" + line.substr(0, sp)); }
    return r; }
static void rescan() {
    if (g_scanning.exchange(true)) return;
    std::thread([] {
        std::string root; { std::lock_guard<std::mutex> lk(g_mx); root = g_set.root; } if (root.empty()) { g_scanning = false; return; }
        unpackBundled(root); unpackOnline(root);
        std::string out; bool ok = runTool("scan --root " + shellQuote(root), [&](const std::string& l) { out += l; });
        std::lock_guard<std::mutex> lk(g_mx); std::set<std::string> on = loadSettings(); for (auto& m : g_mods) if (m.on) on.insert(m.id);
        json::V v; if (ok && json::parse(out, v) && v.t == json::ARR) { g_rootOk = true; g_rootState = "Mods folder ready";
            std::vector<Mod> mods; bool seen = false;
            for (auto& e : v.a) { Mod m; m.id = e["id"].str(); m.name = e["name"].str(); m.author = e["author"].str(); m.version = e["version"].str(); m.desc = e["description"].str(); m.code = e["code"].b; m.converted = e["converted"].b; m.group = e["group"].str(); m.bundled = e["bundled"].b; m.apk = e["apk"].b; m.on = on.count(m.id) > 0;
                if (m.bundled && g_set.bundledSeen.insert(m.id).second) { m.on = true; seen = true; }   // bundled mods start enabled (once: the player's choice is kept after that)
                mods.push_back(m); }
            // sections in a fixed order (Bundled Mods, APK Mods, Mods), each in alphabetical order
            auto sec = [](const Mod& m) { return m.bundled ? 0 : m.apk ? 1 : 2; };
            auto key = [](const Mod& m) { std::string k = m.group + "\x01" + m.name; for (auto& c : k) c = (char)tolower((unsigned char)c); return k; };
            std::stable_sort(mods.begin(), mods.end(), [&](const Mod& a, const Mod& b) { return sec(a) != sec(b) ? sec(a) < sec(b) : key(a) < key(b); });
            g_mods = mods; if (g_sel >= (int)g_mods.size()) g_sel = 0; if (seen) saveSettings(); }
        else { g_rootOk = false; g_rootState = "The mods folder could not be read. Check that file access is allowed, then tap Rescan.\n" + out.substr(0, 300); }
        g_scanning = false; }).detach();
}
static std::atomic<int> g_autoRoot{-1};   // Automatic: -1 not tried yet, 1 a root app answered, 0 no root app (Run script as root)
static bool useScript() { return g_set.startMethod == 2 || (g_set.startMethod == 0 && (g_autoRoot == 0 || (g_autoRoot < 0 && !g_hasSu))); }
static void runLine(const std::string& l) { auto& r = g_run;   // one line of the worker's START output (g_mx held)
    if (!l.compare(0, 5, "STEP ")) r.step = l.substr(5); else if (!l.compare(0, 9, "PROGRESS ")) { int a = 0, b = 0; if (sscanf(l.c_str() + 9, "%d %d", &a, &b) == 2) { r.prog = a; r.total = b; } }
    else if (!l.compare(0, 8, "PROBLEM ")) r.problems.push_back(l.substr(8));
    else if (!l.compare(0, 8, "MISSING ")) { size_t t = l.find('\t'); r.missing.push_back({l.substr(8, t == std::string::npos ? std::string::npos : t - 8), t == std::string::npos ? l.substr(8) : l.substr(t + 1)}); }
    else if (!l.compare(0, 5, "KEPT ")) { for (auto& m : g_mods) if (m.id == l.substr(5)) m.on = true; saveSettings(); r.notes.push_back("Save protection kept a mod on: your saves use its characters or weapons"); } else if (!l.compare(0, 6, "SAVES ")) { r.notes.push_back(l.substr(6)); g_set.importSaves = false; saveSettings(); } else if (!l.compare(0, 5, "DONE ")) { r.step = l.substr(5); r.ok = true; r.finished = true; } else if (!l.compare(0, 6, "ERROR ")) { r.step = l.substr(6); r.ok = false; r.finished = true; }
    if (!l.compare(0, 15, "SCRIPT finished") && !r.finished) { r.finished = true; r.ok = false; r.step = "The start script ended before X DiVE started. See logs/script.txt in the loader folder."; }
    r.log.push_back(l); if (r.log.size() > 400) r.log.erase(r.log.begin()); }
static std::string g_startOnline;   // online.json for the game when START is pressed in an Online room, else empty
static std::string startArgs(const std::string& modsFile) {
    std::string a = "start --root " + shellQuote(g_set.root) + " --mods-file " + shellQuote(modsFile) + " --lib " + shellQuote(g_libDir) + " --self-lib " + shellQuote(g_libDir);
    if (g_set.saveProtection && g_startOnline.empty()) a += " --flag SAVEPROTECT";   // online rooms decide the mods
    if (!g_startOnline.empty()) a += " --flag " + shellQuote("online.json=" + g_startOnline);
    if (g_allowMissing) { a += " --allow-missing"; g_allowMissing = false; }   // one start only
    if (g_set.unlockFps && g_maxHz > 60) a += " --flag FPS_" + std::to_string(g_maxHz);
    if (g_set.importSaves && !g_set.importSlots.empty()) { std::string l; for (auto& sl : g_set.importSlots) l += (l.empty() ? "" : ",") + sl; a += " --import-saves " + shellQuote(l); if (!g_set.steamId.empty()) a += " --steam-id " + shellQuote(g_set.steamId); }
    return a; }
static bool writeText(const std::string& p, const std::string& t) { FILE* f = fopen(p.c_str(), "w"); if (!f) return false; fputs(t.c_str(), f); fclose(f); return true; }
static bool readAll(const std::string& p, std::string& t) { FILE* f = fopen(p.c_str(), "r"); if (!f) return false; t.clear(); char b[8192]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) t.append(b, n); fclose(f); return true; }
static std::atomic<int> g_waitGen{0};
static void startWith(bool useScriptRunner, const std::string& list);
static std::string startOnlineInfo(std::string& list);
static void startGame() {
    if (g_busy.exchange(true)) return;
    std::string list; { std::lock_guard<std::mutex> lk(g_mx); g_startOnline = startOnlineInfo(list); if (g_startOnline.empty()) for (auto& m : g_mods) if (m.on) list += m.id + "\n"; g_run = RunState(); g_run.show = true; g_run.step = "Preparing"; }
    if (g_set.startMethod != 0) { startWith(g_set.startMethod == 2, list); return; }
    // Automatic: ask for root (Magisk, KernelSU, APatch...). With no root app at all, use Run script as root (AYN Thor).
    // A root app that is there but says no is reported as such: that device has no Thor script to fall back to.
    { std::lock_guard<std::mutex> lk(g_mx); g_run.step = "Checking for root access (allow it if your root app asks)"; }
    std::thread([list] {
        std::vector<std::string> said; bool ok = runRoot("version", [&said](const std::string& l) { said.push_back(l); });
        if (!ok && !said.empty()) {   // su exists (it answered) but refused
            { std::lock_guard<std::mutex> lk(g_mx); g_autoRoot = -1; g_run.log.push_back("Root app answered: " + said.front()); g_run.done = true; g_run.ok = false;
              g_run.step = "Your root app (Magisk, KernelSU, APatch...) refused root for X DiVE Mod Loader.\nOpen the root app and allow X DiVE Mod Loader (Magisk: Superuser tab, or the + button there), then press START again.\nIf this device has no root app (AYN Thor), set START to \"Run script as root\" in Settings."; }
            g_busy = false; return; }
        g_autoRoot = ok ? 1 : 0; if (ok) g_hasSu = true;
        { std::lock_guard<std::mutex> lk(g_mx); g_run.log.push_back(ok ? "Root app found: START runs with it" : "No root app answered: using Run script as root"); }
        startWith(!ok, list); }).detach();
}
static void startWith(bool useScriptRunner, const std::string& list) {
    if (!useScriptRunner) {   // a root app (Magisk, KernelSU, ...): run START directly
        std::string modsFile = g_dataDir + "/enabled.txt"; writeText(modsFile, list); chmod(modsFile.c_str(), 0644); chmod(g_dataDir.c_str(), 0711);
        std::string args = startArgs(modsFile);
        std::thread([args] {
            bool ok = runRoot(args, [](const std::string& l) { std::lock_guard<std::mutex> lk(g_mx); runLine(l); });
            { std::lock_guard<std::mutex> lk(g_mx); g_run.done = true; if (!ok && !g_run.finished) { g_run.ok = false; g_run.step = g_set.startMethod == 0 ? "Root access stopped while starting. Press START to try again." : "Root access was refused or is not available. In Settings, set START to Automatic."; } }
            g_busy = false; rescan(); }).detach();
        return;
    }
    // no root app: write start.sh for the device's own root script runner (AYN Thor: Settings > Thor settings > Run script as root)
    std::string root = g_set.root, logs = root + "/logs", modsFile = root + "/cache/start-mods.txt", script = root + "/start.sh";
    mkdir((root + "/cache").c_str(), 0775); mkdir(logs.c_str(), 0775); writeText(modsFile, list);
    unlink((logs + "/last-start.log").c_str()); unlink((logs + "/script.txt").c_str());
    std::string status = g_dataDir + "/start-status.log"; unlink(status.c_str()); chmod(g_dataDir.c_str(), 0771);
    std::string tool = shellQuote(g_libDir + "/libxdtool.so") + " " + startArgs(modsFile) + " --status " + shellQuote(status);
    // The AYN Thor's "Run script as root" sends a script to its root service ONE LINE AT A TIME (each line is its own shell),
    // so start.sh is a single command that runs the real script, cache/run.sh, as a whole.
    std::string rel = root.compare(0, 20, "/storage/emulated/0/") == 0 ? root.substr(20) : std::string();
    std::string runUser = root + "/cache/run.sh", runReal = rel.empty() ? runUser : "/data/media/0/" + rel + "/cache/run.sh";
    if (rel.empty() && root.compare(0, 9, "/storage/") == 0) runReal = "/mnt/media_rw/" + root.substr(9) + "/cache/run.sh";   // SD card
    std::string run = "#!/system/bin/sh\n"
        "# X DiVE Mod Loader " XD_VERSION ": the real start script (start.sh runs this one).\n"
        "export PATH=/system/bin:/system/xbin:/vendor/bin:/product/bin:$PATH\n"
        "trap '' PIPE HUP\n"
        "S=" + shellQuote(status) + "\n"
        "L=''\n"
        "for d in " + shellQuote(logs) + (rel.empty() ? std::string() : " " + shellQuote("/data/media/0/" + rel + "/logs") + " " + shellQuote("/sdcard/" + rel + "/logs")) + " /data/local/tmp; do\n"
        "  mkdir -p \"$d\" 2>/dev/null; if echo started > \"$d/script.txt\" 2>/dev/null; then L=\"$d\"; break; fi\n"
        "done\n"
        "echo 'SCRIPT started' > \"$S\" 2>/dev/null && chmod 644 \"$S\" 2>/dev/null\n"
        "say() { [ -n \"$L\" ] && echo \"$*\" >> \"$L/script.txt\"; echo \"$*\" >> \"$S\" 2>/dev/null; }\n"
        "say \"INFO script: $(id)\"\n"
        "say \"INFO selinux: $(getenforce 2>&1), log folder: ${L:-none}\"\n"
        "say \"INFO worker check: $(" + shellQuote(g_libDir + "/libxdtool.so") + " version 2>&1 | head -n 1)\"\n"
        "if command -v setsid >/dev/null 2>&1; then setsid " + tool + " </dev/null >>\"${L:-/dev/null}/script.txt\" 2>&1 &\n"
        "else nohup " + tool + " </dev/null >>\"${L:-/dev/null}/script.txt\" 2>&1 &\nfi\n"
        "say \"INFO worker started ($!). X DiVE opens by itself when the mods are ready.\"\n"
        "am start -n com.xdive.modloader/.LoaderActivity >/dev/null 2>&1   # back to the loader to show progress\n";
    std::string sh = "#!/system/bin/sh\n"
        "# X DiVE Mod Loader " XD_VERSION ". Run with Settings > Thor settings > Run script as root. Press START in the loader first.\n"
        "if [ -f " + shellQuote(runReal) + " ]; then sh " + shellQuote(runReal) + " </dev/null >/dev/null 2>&1; else sh " + shellQuote(runUser) + " </dev/null >/dev/null 2>&1; fi\n";
    if (!writeText(runUser, run) || !writeText(script, sh)) { std::lock_guard<std::mutex> lk(g_mx); g_run.done = true; g_run.step = "Could not write " + pretty(script) + ". Check that file access is allowed."; g_busy = false; return; }
    chmod(script.c_str(), 0755); chmod(runUser.c_str(), 0755);
    { std::lock_guard<std::mutex> lk(g_mx); g_run.script = true; g_run.step = "Waiting for the start script"; }
    int gen = ++g_waitGen;
    std::thread([logs, status, gen] {   // follow the worker's output (status file; the log in the loader folder as a fallback)
        size_t off = 0; bool seen = false; std::string pend;
        for (int t = 0; gen == g_waitGen; t++) {
            std::string txt, sc; bool haveSt = readAll(status, txt) && !txt.empty();
            if (haveSt) { size_t nl = txt.find('\n'); sc = txt.substr(0, nl == std::string::npos ? txt.size() : nl + 1); txt = nl == std::string::npos ? std::string() : txt.substr(nl + 1); }
            else { readAll(logs + "/last-start.log", txt); readAll(logs + "/script.txt", sc); }
            if (txt.size() > off) { pend += txt.substr(off); off = txt.size(); }
            bool haveSc = !sc.empty(), stop = false;
            { std::lock_guard<std::mutex> lk(g_mx);
              if (!seen && haveSc) { seen = true; g_run.scriptRan = true; g_run.step = "The script is running"; g_run.log.push_back(sc.substr(0, sc.find('\n'))); }
              size_t e; while ((e = pend.find('\n')) != std::string::npos) { std::string l = pend.substr(0, e); pend.erase(0, e + 1); if (!l.empty()) runLine(l); }
              stop = g_run.finished;
              if (seen && off == 0 && t % 10 == 0) { size_t nl = sc.find('\n'); if (nl != std::string::npos && nl + 1 < sc.size()) g_run.scriptOut = sc.substr(nl + 1, 1500); } }   // worker output when it could not start
            if (stop) break; usleep(500000); }
        { std::lock_guard<std::mutex> lk(g_mx); if (gen == g_waitGen) g_run.done = true; }
        g_busy = false; rescan(); }).detach();
}

// ---------------------------------------------------------------- Steam saves (Settings)
struct SteamSaves { bool loading = false, read = false; json::V v; } g_steam;
static void readSteamSaves() {
    { std::lock_guard<std::mutex> lk(g_mx); if (g_steam.loading || g_set.root.empty()) return; g_steam.loading = true; }
    std::string args; { std::lock_guard<std::mutex> lk(g_mx); args = "steamsaves --root " + shellQuote(g_set.root) + (g_set.steamId.empty() ? std::string() : " --steam-id " + shellQuote(g_set.steamId)); }
    std::thread([args] { std::string out; runTool(args, [&](const std::string& l) { out += l; }); json::V v; bool ok = json::parse(out, v) && v.t == json::OBJ;
        std::lock_guard<std::mutex> lk(g_mx); g_steam.loading = false; g_steam.read = true; g_steam.v = ok ? v : json::V();
        if (!ok) return;
        bool changed = false;
        // the Steam account the loader worked out is kept, so the next read (and START) need not search for it again
        if (v["matched"].b && v["steamId"].str() != g_set.steamId) { g_set.steamId = v["steamId"].str(); changed = true; }
        // choices are "<file>><slot>"; keep those whose save is still here (older versions stored a bare slot name: turned into its save)
        std::set<std::string> keep;
        for (auto& c : g_set.importSlots) { size_t gt = c.find('>');
            for (auto& e : v["slots"].a) if (e["listed"].b) {
                if (gt == std::string::npos ? e["slot"].str() == c : e["key"].str() == c.substr(0, gt)) { keep.insert(gt == std::string::npos ? e["key"].str() + ">" + c : c); break; } } }
        // nothing picked yet: each save goes to the slot it had on Steam
        if (keep.empty()) for (auto& e : v["slots"].a) if (e["listed"].b && !e["slot"].str().empty()) keep.insert(e["key"].str() + ">" + e["slot"].str());
        if (keep != g_set.importSlots) { g_set.importSlots = keep; changed = true; }
        if (changed) saveSettings(); }).detach();
}
static std::string slotName(const std::string& s) { return s == "AUTO_SAVE" ? "Auto save" : s.compare(0, 10, "SAVE_DATA_") == 0 ? "Slot " + s.substr(10) : s; }

// ---------------------------------------------------------------- widgets
static bool primaryButton(const char* label, ImVec2 size, bool enabled = true) {
    ImGui::PushStyleColor(ImGuiCol_Button, enabled ? C_ACCENT : C_CONTROL); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, enabled ? rgb(0.68f, 0.46f, 1.0f) : C_CONTROL); ImGui::PushStyleColor(ImGuiCol_ButtonActive, C_ACCENT_DIM);
    ImGui::PushStyleColor(ImGuiCol_Border, enabled ? C_GLOW : C_BORDER); ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, enabled ? px(2) : 1); ImGui::PushFont(g_bold);
    if (!enabled) ImGui::BeginDisabled(); bool r = ImGui::Button(label, size); if (!enabled) ImGui::EndDisabled();
    ImGui::PopFont(); ImGui::PopStyleVar(); ImGui::PopStyleColor(4); return r;
}
static void sectionTitle(const char* t) { ImVec2 p = ImGui::GetCursorScreenPos(); ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + px(3), p.y + ImGui::GetTextLineHeight()), ImGui::GetColorU32(C_ACCENT)); ImGui::SetCursorScreenPos(ImVec2(p.x + px(10), p.y)); ImGui::TextColored(C_ACCENT, "%s", t); }
static bool g_dragged = false;   // the current touch moved (a scroll), so letting go must not click
static bool tapOk() { ImGuiIO& io = ImGui::GetIO(); return !io.MouseReleased[0] || (!g_dragged && io.MouseDownDurationPrev[0] < 0.5f); }   // gamepad/keys always ok
static void dragScroll() { // touch: drag a list to scroll it
    ImGuiIO& io = ImGui::GetIO(); if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseDragging(0, px(6))) { ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseDelta.y); }
}

#include "online.inc"
static std::string startOnlineInfo(std::string& list) { if (!g_net.inRoom) return std::string(); list = g_net.sessionMods;
    for (auto& p : onlinePacks(g_set.root)) list += p + "\n";   // the online game's title, menu and music (startGame already holds g_mx)
    return g_net.sessionInfo; }

// ---------------------------------------------------------------- folder picker (first start, and Settings > Change folder)
static const char* kLegacyRoot = "/storage/emulated/0/XDiVEModLoader";   // where 0.0.1alpha kept everything
struct Picker { bool first = true, loading = false, busy = false, moveOld = true, naming = false, focus = false; int gen = 0; char name[96] = "";
    std::string path = "/storage/emulated/0", err, status; std::vector<std::string> dirs; std::vector<std::pair<std::string, std::string>> vols; } g_pk;
static std::string lowerStr(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
static std::string loaderFolderFor(const std::string& p) { return lowerStr(p.substr(p.rfind('/') + 1)) == "xdivemodloader" ? p : p + "/XDiVEModLoader"; }
static void browse(const std::string& path) {
    int gen; { std::lock_guard<std::mutex> lk(g_mx); g_pk.path = path; g_pk.loading = true; g_pk.err.clear(); g_pk.dirs.clear(); g_pk.naming = false; gen = ++g_pk.gen; }
    std::thread([path, gen] {
        std::string out, vo; bool ok = runTool("dirs " + shellQuote(path), [&](const std::string& l) { out += l; });
        bool vok = ok && runTool("volumes", [&](const std::string& l) { vo += l; });
        std::lock_guard<std::mutex> lk(g_mx); if (gen != g_pk.gen) return; g_pk.loading = false; json::V v, vv;
        if (ok && json::parse(out, v) && v.t == json::OBJ) { for (auto& d : v["dirs"].a) g_pk.dirs.push_back(d.str()); g_pk.err = v["error"].str(); }
        else g_pk.err = "Folders could not be read. Allow file access for X DiVE Mod Loader, then tap Try again.";
        if (vok && json::parse(vo, vv) && vv.t == json::ARR) { g_pk.vols.clear(); for (auto& e : vv.a) g_pk.vols.push_back({e["name"].str(), e["path"].str()}); } }).detach();
}
static void openPicker(bool first) {
    std::string start = "/storage/emulated/0";
    if (!first && !g_set.root.empty()) { start = g_set.root.substr(0, g_set.root.rfind('/')); if (start.empty()) start = "/storage/emulated/0"; }
    g_pk.first = first; g_pk.moveOld = true; g_pk.status.clear(); g_view = PICK; browse(start);
}
static void useFolder() {
    std::string newRoot = loaderFolderFor(g_pk.path), old = g_pk.first ? std::string(kLegacyRoot) : g_set.root;
    bool move = (g_pk.first || g_pk.moveOld) && !old.empty() && old != newRoot;
    g_pk.busy = true; g_pk.status = "Setting up " + pretty(newRoot) + " ...";
    bool first = g_pk.first;
    std::thread([newRoot, old, move, first] {
        std::string log; auto add = [&](const std::string& l) { log += l + "\n"; }; bool ok = true;
        if (move) ok = runTool("move " + shellQuote(old) + " " + shellQuote(newRoot), add);
        if (ok) ok = runTool("setup " + shellQuote(newRoot), add);
        { std::lock_guard<std::mutex> lk(g_mx); g_pk.busy = false;
          if (ok) { struct stat st; if (first && stat((newRoot + "/loader-settings.json").c_str(), &st) == 0) loadSettings(newRoot + "/loader-settings.json");   // after a reinstall: the choices kept in the folder
                    g_set.root = newRoot; saveSettings(); g_view = DASH; g_pk.status.clear(); } else g_pk.status = "This folder could not be used:\n" + log; }
        if (ok) rescan(); }).detach();
}
static void pickerView(float w, float h) {
    std::string go; bool use = false, mk = false;
    { std::lock_guard<std::mutex> lk(g_mx); Picker& k = g_pk; float top = ImGui::GetCursorPosY();
    ImGui::PushFont(g_bold); ImGui::Text("%s", k.first ? "Where should the mod loader keep its files?" : "Change the loader folder"); ImGui::PopFont();
    ImGui::TextColored(C_MUTED, "Open a folder, then tap Use This Folder. An XDiVEModLoader folder is made inside it, with mods, config, saves and logs.");
    std::string dest = loaderFolderFor(k.path); bool moveLine = (!k.first && !g_set.root.empty() && dest != g_set.root) || (k.first && dest != kLegacyRoot);
    int lines = 1 + (moveLine ? 1 : 0) + (k.first ? 1 : 0) + (k.status.empty() ? 0 : 1 + (int)std::count(k.status.begin(), k.status.end(), (char)10));
    float bottom = lines * ImGui::GetFrameHeightWithSpacing() + px(50) + ImGui::GetStyle().ItemSpacing.y * 2, lh = h - (ImGui::GetCursorPosY() - top) - bottom;
    ImGui::BeginChild("vols", ImVec2(w * 0.27f, lh), ImGuiChildFlags_Borders); sectionTitle("L O C A T I O N S"); ImGui::Spacing();
    bool atVol = false; for (auto& v : k.vols) { bool in = k.path == v.second || k.path.compare(0, v.second.size() + 1, v.second + "/") == 0; if (k.path == v.second) atVol = true;
        if (ImGui::Selectable(v.first.c_str(), in) && tapOk()) go = v.second; }
    if (k.vols.empty()) { atVol = k.path == "/storage/emulated/0"; if (ImGui::Selectable("Internal storage", true)) go = "/storage/emulated/0"; }
    ImGui::EndChild(); ImGui::SameLine();
    ImGui::BeginChild("browse", ImVec2(0, lh), ImGuiChildFlags_Borders);
    if (atVol) ImGui::BeginDisabled(); if (ImGui::Button("Up", ImVec2(px(90), 0))) go = k.path.substr(0, k.path.rfind('/')); if (atVol) ImGui::EndDisabled();
    ImGui::SameLine(); if (ImGui::Button("New folder", ImVec2(px(150), 0))) { k.naming = !k.naming; k.name[0] = 0; k.focus = true; }
    ImGui::SameLine(); ImGui::TextColored(C_ACCENT, "%s", pretty(k.path).c_str());
    if (k.naming) { ImGui::SetNextItemWidth(px(320)); if (k.focus) { ImGui::SetKeyboardFocusHere(); k.focus = false; }
        bool enter = ImGui::InputTextWithHint("##nf", "Folder name", k.name, sizeof k.name, ImGuiInputTextFlags_EnterReturnsTrue); ImGui::SameLine();
        std::string n = k.name; bool valid = !n.empty() && n != "." && n != ".." && n.find('/') == std::string::npos;
        if (!valid) ImGui::BeginDisabled(); if (ImGui::Button("Create") || (enter && valid)) mk = true; if (!valid) ImGui::EndDisabled(); }
    ImGui::Separator();
    ImGui::BeginChild("dirs", ImVec2(0, 0)); dragScroll();
    if (k.loading) ImGui::TextColored(C_MUTED, "Loading...");
    else if (!k.err.empty()) { ImGui::TextColored(C_WARN, "%s", k.err.c_str()); if (ImGui::Button("Try again")) go = k.path; }
    else if (k.dirs.empty()) ImGui::TextColored(C_MUTED, "No folders here. You can use this one, or make a new folder.");
    for (auto& d : k.dirs) { ImGui::PushID(d.c_str()); if (ImGui::Selectable((d + "/").c_str(), false, 0, ImVec2(0, ImGui::GetTextLineHeight() + px(10))) && tapOk()) go = k.path + "/" + d; ImGui::PopID(); }
    ImGui::EndChild(); ImGui::EndChild();
    // choice
    ImGui::TextColored(C_MUTED, "Mods will go in:"); ImGui::SameLine(); ImGui::Text("%s/mods", pretty(dest).c_str());
    if (!k.first && !g_set.root.empty() && dest != g_set.root) ImGui::Checkbox(("Move my mods, config and saves from " + pretty(g_set.root)).c_str(), &k.moveOld);
    else if (k.first && dest != kLegacyRoot) ImGui::TextColored(C_MUTED, "Anything already in Internal storage/XDiVEModLoader is moved here.");
    if (k.first) ImGui::TextColored(C_MUTED, "Reinstalled the loader? Pick the same folder as before: your mods and settings are still there and come back.");
    if (!k.status.empty()) ImGui::TextColored(k.busy ? C_ACCENT : C_BAD, "%s", k.status.c_str());
    float bw = px(260); ImGui::SetCursorPosX(ImGui::GetCursorPosX() + w - bw - (k.first ? 0 : px(160) + ImGui::GetStyle().ItemSpacing.x));
    if (!k.first) { if (ImGui::Button("Cancel", ImVec2(px(160), px(50))) && !k.busy) g_view = SETTINGS; ImGui::SameLine(); }
    if (primaryButton(k.busy ? "Setting up..." : "Use This Folder", ImVec2(bw, px(50)), !k.busy && !k.loading && k.err.empty())) use = true; }
    if (mk) { std::string p = g_pk.path + "/" + g_pk.name; std::thread([p] { runTool("mkdir " + shellQuote(p), [](const std::string&) {}); browse(p); }).detach(); }
    else if (!go.empty()) browse(go);
    if (use) useFolder();
}

// ---------------------------------------------------------------- views
static void header(float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList(); ImVec2 p = ImGui::GetCursorScreenPos();
    float r = px(18); ImVec2 c(p.x + r, p.y + r + px(2)); dl->AddCircleFilled(c, r, ImGui::GetColorU32(C_ACCENT)); dl->AddText(g_bold, g_bold->FontSize, ImVec2(c.x - px(7), c.y - g_bold->FontSize / 2), IM_COL32_WHITE, "X");
    ImGui::SetCursorScreenPos(ImVec2(p.x + r * 2 + px(14), p.y)); ImGui::BeginGroup(); ImGui::PushFont(g_big); ImGui::Text("MEGA MAN X DiVE Offline"); ImGui::PopFont(); ImGui::TextColored(C_MUTED, "ANDROID MOD LOADER"); ImGui::EndGroup();
    float bw = px(120), y = p.y + px(4);
    if (g_view == DASH) { ImGui::SetCursorScreenPos(ImVec2(p.x + w - bw * 3 - px(20), y)); if (ImGui::Button("Settings", ImVec2(bw, 0))) g_view = SETTINGS; ImGui::SameLine(); if (ImGui::Button("Mods", ImVec2(bw, 0))) g_view = MODS;
        ImGui::SameLine(); if (ImGui::Button(g_net.inRoom ? "Online *" : "Online", ImVec2(bw, 0))) { onlineEnter(); g_view = ONLINE; } }
    else if (g_view != PICK) { ImGui::SetCursorScreenPos(ImVec2(p.x + w - bw, y)); if (ImGui::Button("< Back", ImVec2(bw, 0))) g_view = DASH; }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + px(64))); ImVec2 a = ImGui::GetCursorScreenPos();
    dl->AddRectFilledMultiColor(a, ImVec2(a.x + w, a.y + px(2)), ImGui::GetColorU32(C_ACCENT), ImGui::GetColorU32(C_ACCENT_DIM), ImGui::GetColorU32(rgb(0.2f, 0.2f, 0.35f)), ImGui::GetColorU32(C_ACCENT));
    ImGui::Dummy(ImVec2(w, px(14)));
}
static void dashboard(float w, float h) {
    std::lock_guard<std::mutex> lk(g_mx); int on = 0, code = 0; for (auto& m : g_mods) { if (m.on) on++; if (m.on && m.code) code++; }
    float lw = w * 0.38f;
    ImGui::BeginChild("game", ImVec2(lw, h), ImGuiChildFlags_Borders);
    ImGui::PushFont(g_bold); ImGui::Text("X DiVE Offline"); ImGui::PopFont(); ImGui::TextColored(C_MUTED, "jp.co.capcom.rxdoff  (Play Store 1.0.2)"); ImGui::Spacing();
    ImGui::TextColored(g_rootOk ? C_OK : C_WARN, "%s", g_rootState.c_str());
    ImGui::TextColored(C_MUTED, "START uses:"); ImGui::SameLine(); ImGui::TextWrapped("%s", g_set.startMethod == 1 ? "root app" : g_set.startMethod == 2 ? "Run script as root (device settings)" : g_autoRoot == 1 ? "Automatic: root app" : g_autoRoot == 0 ? "Automatic: Run script as root" : "Automatic (root app if there is one, otherwise Run script as root)"); ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
    ImGui::TextColored(C_MUTED, "Mods folder"); ImGui::TextWrapped("%s/mods", pretty(g_set.root).c_str()); ImGui::Spacing();
    ImGui::TextColored(C_MUTED, "Installed mods"); ImGui::Text("%d found, %d enabled", (int)g_mods.size(), on); ImGui::Spacing();
    if (ImGui::Button(g_scanning ? "Scanning..." : "Rescan mods folder", ImVec2(-1, 0))) rescan();
    ImGui::EndChild(); ImGui::SameLine();
    ImGui::BeginChild("how", ImVec2(0, h), ImGuiChildFlags_Borders); dragScroll();
    sectionTitle("H O W   T O   A D D   M O D S"); ImGui::Spacing();
    ImGui::TextWrapped("1. Download PC mods (Tangerine / BepInEx format) from Nexus Mods.\n2. Copy each mod folder into %s/mods. Folders like BepInEx/mods/... work as they are. Put .cfg files in the config folder. Mods already converted for Android go in the apkmods folder instead.\n3. Open Mods, switch on the ones you want, then press START.\n\nThe loader converts new mods for Android the first time (this can take a minute), installs them, and starts X DiVE with them loaded. Switching a mod off and pressing START removes it again.", pretty(g_set.root).c_str());
    ImGui::Spacing(); if (code) ImGui::TextColored(C_WARN, "%d enabled mod(s) contain PC code (.dll). Their data loads, but their custom code needs an Android port.", code);
    if (!g_run.log.empty() && !g_run.show) { ImGui::Spacing(); sectionTitle("L A S T   S T A R T"); ImGui::TextColored(g_run.ok ? C_OK : C_BAD, "%s", g_run.step.c_str()); for (auto& n : g_run.notes) ImGui::TextColored(C_OK, "- %s", n.c_str()); for (auto& p : g_run.problems) ImGui::TextColored(C_WARN, "- %s", p.c_str()); }
    ImGui::EndChild();
}
static void modsView(float w, float h) {
    std::lock_guard<std::mutex> lk(g_mx);
    if (ImGui::Button(g_scanning ? "Scanning..." : "Rescan")) rescan(); ImGui::SameLine(); if (ImGui::Button("Enable all")) { for (auto& m : g_mods) m.on = true; saveSettings(); }
    ImGui::SameLine(); if (ImGui::Button("Disable all")) { for (auto& m : g_mods) m.on = false; saveSettings(); }
    ImGui::SameLine(); ImGui::SetNextItemWidth(px(360)); ImGui::InputTextWithHint("##s", "Search mods...", g_search, sizeof g_search);
    {   // list options: a button with three lines (wide to narrow), under "< Back"
        float bh = ImGui::GetFrameHeight(), bw = px(64); ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - bw);
        ImVec2 bp = ImGui::GetCursorScreenPos(); if (ImGui::Button("##view", ImVec2(bw, bh)) && tapOk()) ImGui::OpenPopup("viewMenu");
        ImDrawList* dl = ImGui::GetWindowDrawList(); ImU32 c = ImGui::GetColorU32(C_TEXT); float cx = bp.x + bw * 0.5f, cy = bp.y + bh * 0.5f, t = px(3.5f), gap = px(8);
        for (int k = 0; k < 3; k++) { float half = px(14) - k * px(4.5f); float y = cy + (k - 1) * gap; dl->AddLine(ImVec2(cx - half, y), ImVec2(cx + half, y), c, t);
            dl->AddCircleFilled(ImVec2(cx - half, y), t * 0.5f, c); dl->AddCircleFilled(ImVec2(cx + half, y), t * 0.5f, c); }
        ImGui::SetNextWindowPos(ImVec2(bp.x + bw, bp.y + bh + px(4)), ImGuiCond_Always, ImVec2(1, 0));
        if (ImGui::BeginPopup("viewMenu")) { if (ImGui::Checkbox("Group by subfolder", &g_set.groupBySubfolder)) saveSettings(); ImGui::EndPopup(); } }
    float lw = w * 0.42f, lh = h - ImGui::GetFrameHeightWithSpacing();
    ImGui::BeginChild("list", ImVec2(lw, lh), ImGuiChildFlags_Borders); dragScroll();
    std::string q = g_search; auto lo = [](std::string x) { for (auto& c : x) c = (char)tolower((unsigned char)c); return x; };
    auto match = [&](const Mod& m) { return q.empty() || lo(m.name + " " + m.id + " " + m.group).find(lo(q)) != std::string::npos; };
    auto row = [&](int i) { Mod& m = g_mods[i];   // one mod: checkbox (light blue for bundled mods), name, state
        bool blue = m.bundled || m.apk; ImGui::PushID(i); if (blue) ImGui::PushStyleColor(ImGuiCol_CheckMark, C_BUNDLED);
        if (ImGui::Checkbox("##on", &m.on)) { if (tapOk()) saveSettings(); else m.on = !m.on; } if (blue) ImGui::PopStyleColor(); ImGui::SameLine();
        std::string label = m.name + "\n" + (m.version.empty() ? std::string("") : m.version + "  ") + (m.converted ? "ready" : "not converted yet") + (m.code ? "  (has PC code)" : "");
        if (ImGui::Selectable(label.c_str(), g_sel == i, 0, ImVec2(0, ImGui::GetTextLineHeight() * 2 + px(4))) && tapOk()) g_sel = i; ImGui::PopID(); };
    auto header = [&](const char* t) { ImGui::PushStyleColor(ImGuiCol_Header, C_CONTROL); ImGui::Selectable(t, true, ImGuiSelectableFlags_Disabled); ImGui::PopStyleColor(); };
    if (g_mods.empty()) ImGui::TextWrapped("%s", g_rootOk ? ("No mods yet. Copy PC mod folders into " + pretty(g_set.root) + "/mods, then tap Rescan.").c_str() : g_rootState.c_str());
    // Bundled Mods: one row per collab (all its mods on/off), the triangle at the right end opens it to switch single mods
    static std::set<std::string> open;
    std::vector<std::string> groups; for (auto& m : g_mods) if (m.bundled && std::find(groups.begin(), groups.end(), m.group) == groups.end()) groups.push_back(m.group);
    if (!groups.empty()) header("  Bundled Mods");
    for (auto& g : groups) {
        std::vector<int> ids; int on = 0; bool any = false; for (int i = 0; i < (int)g_mods.size(); i++) if (g_mods[i].bundled && g_mods[i].group == g) { ids.push_back(i); on += g_mods[i].on; any |= match(g_mods[i]); }
        if (!any && !match(Mod{"", g})) continue;
        ImGui::PushID(g.c_str()); bool all = on == (int)ids.size(), mixed = on > 0 && !all, v = all;
        ImGui::PushStyleColor(ImGuiCol_CheckMark, C_BUNDLED); if (mixed) ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
        if (ImGui::Checkbox("##all", &v)) { if (tapOk()) { for (int i : ids) g_mods[i].on = !all; saveSettings(); } }
        if (mixed) ImGui::PopItemFlag(); ImGui::PopStyleColor(); ImGui::SameLine();
        bool isOpen = open.count(g) > 0 || (!q.empty() && any); float tri = px(30), right = ImGui::GetContentRegionAvail().x;
        ImGui::BeginGroup(); ImGui::PushFont(g_bold); ImGui::TextUnformatted(g.c_str()); ImGui::PopFont(); ImGui::TextColored(C_MUTED, "%d of %d enabled", on, (int)ids.size()); ImGui::EndGroup();
        ImGui::SameLine(ImGui::GetCursorPosX() + right - tri - px(8)); ImVec2 tp = ImGui::GetCursorScreenPos(); float th = ImGui::GetTextLineHeight() * 2;
        if (ImGui::InvisibleButton("##tri", ImVec2(tri, th)) && tapOk()) { if (open.count(g)) open.erase(g); else open.insert(g); }
        ImU32 col = ImGui::GetColorU32(ImGui::IsItemHovered() ? C_TEXT : C_BUNDLED); float cx = tp.x + tri * 0.5f, cy = tp.y + th * 0.5f, r = px(8);
        if (isOpen) ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(cx - r, cy - r * 0.55f), ImVec2(cx + r, cy - r * 0.55f), ImVec2(cx, cy + r * 0.75f), col);   // pointing down: open
        else ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(cx - r * 0.55f, cy - r), ImVec2(cx - r * 0.55f, cy + r), ImVec2(cx + r * 0.75f, cy), col);         // pointing right: collapsed
        ImGui::PopID();
        if (isOpen) { ImGui::Indent(px(34)); for (int i : ids) if (match(g_mods[i])) row(i); ImGui::Unindent(px(34)); }
        ImGui::Spacing(); }
    // APK Mods (made for Android, from apkmods/), then the player's PC mods (from mods/)
    bool anyApk = false, anyOwn = false; for (auto& m : g_mods) { anyApk |= m.apk; anyOwn |= !m.bundled && !m.apk; }
    // with "Group by subfolder" (list options button), mods in sub-folders of mods/ or apkmods/ are listed under the sub-folder's name
    auto section = [&](bool apk) {
        auto sub = [&](const Mod& m) { std::string id = apk ? m.id.substr(4) : m.id; size_t sl = id.rfind('/'); return g_set.groupBySubfolder && sl != std::string::npos ? id.substr(0, sl) : std::string(); };
        std::vector<int> ids; for (int i = 0; i < (int)g_mods.size(); i++) if (!g_mods[i].bundled && g_mods[i].apk == apk && match(g_mods[i])) ids.push_back(i);
        std::stable_sort(ids.begin(), ids.end(), [&](int a, int b) { std::string sa = lo(sub(g_mods[a])), sb = lo(sub(g_mods[b])); return sa != sb ? sa < sb : lo(g_mods[a].name) < lo(g_mods[b].name); });   // loose mods first, then each sub-folder
        std::string cur; bool ind = false;
        for (int i : ids) { std::string s = sub(g_mods[i]);
            if (s != cur) { if (ind) ImGui::Unindent(px(20)); cur = s; ind = !s.empty(); if (ind) { ImGui::TextColored(C_MUTED, "%s", s.c_str()); ImGui::Indent(px(20)); } }
            row(i); }
        if (ind) ImGui::Unindent(px(20)); };
    if (anyApk) { header("  APK Mods"); section(true); ImGui::Spacing(); }
    if (anyOwn && (anyApk || !groups.empty())) header("  Mods");
    section(false);
    ImGui::EndChild(); ImGui::SameLine();
    ImGui::BeginChild("detail", ImVec2(0, lh), ImGuiChildFlags_Borders); dragScroll();
    if (g_sel < (int)g_mods.size()) { Mod& m = g_mods[g_sel];
        ImGui::PushFont(g_bold); ImGui::TextColored(m.bundled || m.apk ? C_BUNDLED : C_ACCENT, "%s", m.name.c_str()); ImGui::PopFont(); ImGui::TextColored(C_MUTED, "%s", m.bundled ? ("Bundled with the loader: " + m.group).c_str() : m.apk ? ("Made for Android (apkmods/" + m.id.substr(4) + ")").c_str() : m.id.c_str());
        if (!m.version.empty()) ImGui::TextColored(C_MUTED, "Version %s", m.version.c_str()); if (!m.author.empty()) ImGui::TextColored(C_MUTED, "by: %s", m.author.c_str()); ImGui::Spacing();
        if (!m.desc.empty()) ImGui::TextWrapped("%s", m.desc.c_str()); ImGui::Spacing();
        ImGui::TextColored(m.on ? C_OK : C_MUTED, m.on ? "Enabled" : "Disabled");
        ImGui::TextColored(m.converted ? C_OK : C_MUTED, m.apk ? "Made for Android: installed as it is" : m.converted ? "Converted for Android" : "Will be converted when you press START");
        if (m.code) ImGui::TextWrapped("This mod includes PC code (.dll). Its tables, models and images load on Android, but its custom code does not run until an Android port exists.");
        if (ImGui::Button(m.on ? "Disable" : "Enable", ImVec2(px(160), 0))) { m.on = !m.on; saveSettings(); } }
    ImGui::EndChild();
}
static void settingsView(float w, float h) {
    ImGui::BeginChild("set", ImVec2(w, h), ImGuiChildFlags_Borders); dragScroll();
    sectionTitle("S T E A M   S A V E S"); ImGui::Spacing();
    { static bool asked = false; if (!asked) { asked = true; readSteamSaves(); } }
    { std::lock_guard<std::mutex> lk(g_mx); const json::V& v = g_steam.v;
      ImGui::PushStyleColor(ImGuiCol_Text, C_MUTED); ImGui::TextWrapped("Bring your PC (Steam) progress to this device. Copy the PC game's save files into %s/saves: the files with 32-character names (like EA1851C2C704EDBCA7A1BC02DFA279F4). Each save is set to the slot it had on Steam; you can pick a different slot for any of them.", pretty(g_set.root).c_str()); ImGui::PopStyleColor();
      if (g_steam.loading || !g_steam.read) ImGui::TextColored(C_MUTED, "Reading the saves folder... The first time, working out the Steam slot order can take up to a minute.");
      else {
        if (!v["error"].str().empty()) ImGui::TextColored(C_WARN, "%s", v["error"].str().c_str()); else if (v.t != json::OBJ) ImGui::TextColored(C_WARN, "The saves folder could not be read.");
        if (!v["note"].str().empty()) { ImGui::PushStyleColor(ImGuiCol_Text, C_MUTED); ImGui::TextWrapped("%s", v["note"].str().c_str()); ImGui::PopStyleColor(); }
        if (!v["slots"].a.empty()) {
            static const char* kTargets[7] = {"Don't import", "Auto save", "Slot 1", "Slot 2", "Slot 3", "Slot 4", "Slot 5"};
            static const char* kSlotIds[6] = {"AUTO_SAVE", "SAVE_DATA_1", "SAVE_DATA_2", "SAVE_DATA_3", "SAVE_DATA_4", "SAVE_DATA_5"};
            int n = 0;
            for (auto& e : v["slots"].a) { std::string key = e["key"].str(), from = e["slot"].str(); n++; char t[240];
                std::string name = from.empty() ? "Steam save " + std::to_string(n) : "Steam " + slotName(from);
                if (e["listed"].b) { time_t st = (time_t)e["saved"].num(); char d[40] = "?"; if (st > 0) strftime(d, sizeof d, "%Y-%m-%d %H:%M", localtime(&st)); long pt = (long)e["time"].num();
                    snprintf(t, sizeof t, "%s    %ld h %02ld min played, saved %s", name.c_str(), pt / 3600, pt / 60 % 60, d); }
                else snprintf(t, sizeof t, "%s    (not in the Steam slot list, cannot be imported)", name.c_str());
                int cur = 0; for (auto& c : g_set.importSlots) if (c.compare(0, key.size() + 1, key + ">") == 0) for (int k = 0; k < 6; k++) if (c.substr(key.size() + 1) == kSlotIds[k]) cur = k + 1;
                ImGui::PushID(key.c_str()); if (!e["listed"].b) ImGui::BeginDisabled();
                ImGui::SetNextItemWidth(px(260));
                if (ImGui::BeginCombo("##to", kTargets[cur])) {
                    for (int k = 0; k < 7; k++) if (ImGui::Selectable(kTargets[k], k == cur) && tapOk()) {
                        for (auto it = g_set.importSlots.begin(); it != g_set.importSlots.end();) {   // one save per slot: drop this save's old choice and any other save sent to the same slot
                            size_t gt = it->find('>'); bool mine = it->compare(0, key.size() + 1, key + ">") == 0, same = k > 0 && gt != std::string::npos && it->substr(gt + 1) == kSlotIds[k - 1];
                            it = mine || same ? g_set.importSlots.erase(it) : std::next(it); }
                        if (k > 0) g_set.importSlots.insert(key + ">" + kSlotIds[k - 1]); saveSettings(); }
                    ImGui::EndCombo(); }
                ImGui::SameLine(); ImGui::TextUnformatted(t);
                if (!e["listed"].b) ImGui::EndDisabled(); ImGui::PopID(); }
            if (ImGui::Checkbox("Import the chosen saves at the next START", &g_set.importSaves)) saveSettings();
            ImGui::PushStyleColor(ImGuiCol_Text, C_MUTED); ImGui::TextWrapped("Each save replaces the slot picked for it in X DiVE on this device. Your current X DiVE saves are backed up to saves/backup first. If you used mods on PC, turn on the same mods here before loading those saves."); ImGui::PopStyleColor();
            if (!v["androidKeys"].b) ImGui::TextColored(C_WARN, "X DiVE may need to run once with this loader version first, so the loader learns its save names. If the import cannot run yet, START says so and it runs at the next START."); }
        if (ImGui::Button("Check the saves folder again")) g_steam.read = false; }
    }
    { bool again; { std::lock_guard<std::mutex> lk(g_mx); again = !g_steam.read && !g_steam.loading; } if (again) readSteamSaves(); }
    ImGui::Spacing();
    sectionTitle("S A V E S"); ImGui::Spacing();
    if (ImGui::Checkbox("Save protection", &g_set.saveProtection)) saveSettings();
    ImGui::PushStyleColor(ImGuiCol_Text, C_MUTED); ImGui::TextWrapped("Keeps your saves loading when you switch mods off. If your saves own or use characters or weapons from a mod that is switched off, X DiVE stops on its loading screen. With this on, START keeps such mods on by itself (and says which). With it off, START asks first."); ImGui::PopStyleColor();
    ImGui::Spacing();
    sectionTitle("G A M E"); ImGui::Spacing();
    if (g_maxHz > 60) { char t[96]; snprintf(t, sizeof t, "Unlock frame rate (up to this screen's maximum, %d FPS)", g_maxHz); if (ImGui::Checkbox(t, &g_set.unlockFps)) saveSettings();
        ImGui::PushStyleColor(ImGuiCol_Text, C_MUTED); ImGui::TextWrapped("X DiVE's Settings > Graphics > FPS gets a third choice at this screen's highest refresh rate, like the PC version: %d on this screen (a 144 or 165 Hz screen gets 144 or 165). Pick it in the game. Applies from the next START.", g_maxHz); ImGui::PopStyleColor(); }
    else { ImGui::PushStyleColor(ImGuiCol_Text, C_MUTED); ImGui::TextWrapped("Frame rate: this screen runs at 60 Hz or less, so X DiVE's 30 and 60 FPS choices already cover it."); ImGui::PopStyleColor(); }
    ImGui::Spacing();
    sectionTitle("L A U N C H E R"); ImGui::Spacing();
    if (ImGui::Checkbox("Close the loader after X DiVE starts", &g_set.closeAfterStart)) saveSettings();
    if (ImGui::Checkbox("Show the full log while starting", &g_set.verboseLog)) saveSettings(); ImGui::Spacing();
    sectionTitle("S T A R T"); ImGui::Spacing();
    { const char* items[] = {"Automatic", "Root app (Magisk, KernelSU...)", "Run script as root (AYN Thor settings)"}; ImGui::SetNextItemWidth(px(460));
      if (ImGui::Combo("How START gets root", &g_set.startMethod, items, 3)) saveSettings();
      ImGui::PushStyleColor(ImGuiCol_Text, C_MUTED); ImGui::TextWrapped("%s", g_set.startMethod == 0 ? "Automatic (recommended): START asks for root first (Magisk, KernelSU, APatch...). With no root app it writes start.sh for the device's Run script as root option (AYN Thor)." : g_set.startMethod == 1 ? "Always uses a root app. Pick Automatic if START keeps failing." : "Always writes start.sh for Run script as root. Pick Automatic if your device has a root app."); ImGui::PopStyleColor();
      ImGui::Spacing(); }
    sectionTitle("F I L E S"); ImGui::Spacing();
    { std::string r = pretty(g_set.root); ImGui::TextColored(C_MUTED, "Loader folder"); ImGui::TextWrapped("%s", r.c_str());
      if (ImGui::Button("Change folder...", ImVec2(px(220), 0))) openPicker(false);
      ImGui::Spacing(); ImGui::TextWrapped("mods: PC mod folders\napkmods: mods already converted for Android\nconfig: .cfg files for code mods\nsaves: Steam save files to import (backups of replaced saves go in saves/backup)\nlogs: last-start.log\ncache: converted mods (safe to delete)\nGame files replaced for icons are backed up next to the game and restored when you change mods."); }
    ImGui::EndChild();
}
static void runPopup(float w) {
    if (!g_run.show) return; ImGui::OpenPopup("start"); ImGui::SetNextWindowSize(ImVec2(w * 0.7f, 0)); ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("start", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
        std::lock_guard<std::mutex> lk(g_mx);
        ImGui::PushFont(g_bold); ImGui::TextColored(g_run.done ? (g_run.ok ? C_OK : C_BAD) : C_ACCENT, "%s", g_run.done ? (g_run.ok ? "X DiVE started" : "Start failed") : "Starting X DiVE"); ImGui::PopFont();
        ImGui::TextWrapped("%s", g_run.step.c_str());
        if (g_run.script && !g_run.done && !g_run.scriptRan) {
            ImGui::Spacing(); sectionTitle("R U N   T H E   S T A R T   S C R I P T"); ImGui::Spacing();
            ImGui::TextWrapped("1. Open Android Settings > Thor settings (Odin settings on some firmware) > Run script as root.\n2. Pick this file:  %s/start.sh\n3. The loader comes back by itself and shows progress, then X DiVE opens by itself.", pretty(g_set.root).c_str());
            if (ImGui::Button("Open Android Settings", ImVec2(px(300), 0))) javaCall("openSettings", false); ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(px(160), 0))) { g_waitGen++; g_run.done = true; g_run.step = "Cancelled"; g_run.ok = false; } }
        if (!g_run.scriptOut.empty()) ImGui::TextColored(C_WARN, "Script output:\n%s", g_run.scriptOut.c_str());
        if (g_run.total) ImGui::ProgressBar((float)g_run.prog / g_run.total, ImVec2(-1, 0)); else if (!g_run.done && (!g_run.script || g_run.scriptRan)) ImGui::ProgressBar(-1.0f * (float)ImGui::GetTime(), ImVec2(-1, 0));
        ImGui::BeginChild("log", ImVec2(-1, px(g_set.verboseLog ? 300 : 150)), ImGuiChildFlags_Borders); dragScroll();
        for (auto& n : g_run.notes) ImGui::TextColored(C_OK, "%s", n.c_str());
        for (auto& p : g_run.problems) ImGui::TextColored(C_WARN, "%s", p.c_str());
        if (g_set.verboseLog || g_run.done) for (auto& l : g_run.log) ImGui::TextColored(C_MUTED, "%s", l.c_str()); if (!g_run.done) ImGui::SetScrollHereY(1.0f);
        ImGui::EndChild();
        if (g_run.done && !g_run.ok && !g_run.missing.empty()) {   // the saves need mods that are switched off
            ImGui::Spacing(); ImGui::TextColored(C_WARN, "Switched off, but your saves use their characters or weapons:"); for (auto& m : g_run.missing) ImGui::BulletText("%s", m.second.c_str());
            if (!g_set.saveProtection) { ImGui::PushStyleColor(ImGuiCol_Text, C_MUTED); ImGui::TextWrapped("Tip: turn on Save protection in Settings, and START keeps mods like these on by itself whenever your saves need them."); ImGui::PopStyleColor(); }
            ImGui::Spacing(); float bw = (ImGui::GetContentRegionAvail().x - px(10)) / 2;
            if (primaryButton("Turn them on and START", ImVec2(bw, px(44)))) { g_after = 1; g_run.show = false; ImGui::CloseCurrentPopup(); } ImGui::SameLine();
            if (ImGui::Button("Start anyway", ImVec2(bw, px(44)))) { g_after = 2; g_run.show = false; ImGui::CloseCurrentPopup(); }
            if (ImGui::Button("Cancel", ImVec2(-1, px(40)))) { g_run.show = false; ImGui::CloseCurrentPopup(); } }
        else if (g_run.done) { if (primaryButton("OK", ImVec2(-1, px(44)))) { g_run.show = false; ImGui::CloseCurrentPopup(); } }
        ImGui::EndPopup();
    }
    if (g_after) { int a = g_after; g_after = 0;
        if (a == 1) { std::lock_guard<std::mutex> lk(g_mx); for (auto& mm : g_run.missing) for (auto& m : g_mods) if (m.id == mm.first) m.on = true; saveSettings(); }
        g_allowMissing = a == 2; startGame(); }
}

// ---------------------------------------------------------------- main
int main(int, char**) {
    Dl_info di; if (dladdr((void*)&main, &di) && di.dli_fname) { g_libDir = di.dli_fname; g_libDir = g_libDir.substr(0, g_libDir.rfind('/')); }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS)) return 1;
    const char* pref = SDL_GetAndroidInternalStoragePath(); g_dataDir = pref ? pref : ".";
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_Window* win = SDL_CreateWindow("X DiVE Mod Loader", 1280, 720, SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY); if (!win) return 2;
    SDL_GLContext gl = SDL_GL_CreateContext(win); SDL_GL_MakeCurrent(win, gl); SDL_GL_SetSwapInterval(1);
    IMGUI_CHECKVERSION(); ImGui::CreateContext(); ImGuiIO& io = ImGui::GetIO(); io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard; io.IniFilename = nullptr;
    int ww, wh; SDL_GetWindowSizeInPixels(win, &ww, &wh); g_scale = std::max(1.0f, std::min(ww / 1280.0f, wh / 720.0f));
    auto loadFont = [](const char* path, float size) -> ImFont* { size_t n = 0; void* d = SDL_LoadFile(path, &n); if (!d) return ImGui::GetIO().Fonts->AddFontDefault(); ImFontConfig c; c.FontDataOwnedByAtlas = true; void* own = IM_ALLOC(n); memcpy(own, d, n); SDL_free(d); return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(own, (int)n, size, &c); };
    g_font = loadFont("fonts/LatoLatin-Regular.ttf", px(20)); g_bold = loadFont("fonts/LatoLatin-Bold.ttf", px(21)); g_big = loadFont("fonts/LatoLatin-Regular.ttf", px(28));
    applyTheme(); ImGui_ImplSDL3_InitForOpenGL(win, gl); ImGui_ImplOpenGL3_Init("#version 300 es");
    signal(SIGPIPE, SIG_IGN); loadSettings(); g_hasSu = findSu(); g_filesOk = javaCall("hasAllFiles", true); g_maxHz = javaInt("maxRefreshRate"); bool begun = false;
    bool quit = false;
    while (!quit) {
        SDL_Event e; while (SDL_PollEvent(&e)) { ImGui_ImplSDL3_ProcessEvent(&e); if (e.type == SDL_EVENT_QUIT) quit = true;
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_AC_BACK) { if (g_run.show && g_run.done) g_run.show = false; else if (g_view == PICK) { if (g_pk.first) quit = true; else if (!g_pk.busy) g_view = SETTINGS; } else if (g_view != DASH) g_view = DASH; else quit = true; }
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST && g_view != DASH && !g_run.show) { if (g_view != PICK) g_view = DASH; else if (!g_pk.first && !g_pk.busy) g_view = SETTINGS; }
            if (e.type == SDL_EVENT_GAMEPAD_ADDED) SDL_OpenGamepad(e.gdevice.which); }
        if (!g_filesOk) { static int t = 0; if (++t % 30 == 0) g_filesOk = javaCall("hasAllFiles", true); }
        if (g_filesOk && !begun) { begun = true; if (g_set.root.empty()) openPicker(true); else rescan(); }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame(); ImGui::NewFrame();
        { ImGuiIO& io = ImGui::GetIO(); if (io.MouseClicked[0]) g_dragged = false; if (io.MouseDown[0] && ImGui::IsMouseDragging(0, px(6))) g_dragged = true; }
        const ImGuiViewport* vp = ImGui::GetMainViewport(); ImGui::SetNextWindowPos(vp->WorkPos); ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
        float W = ImGui::GetContentRegionAvail().x, H = ImGui::GetContentRegionAvail().y; header(W);
        float footer = px(78), bodyH = ImGui::GetContentRegionAvail().y - footer;
        if (!g_filesOk) { ImGui::BeginChild("perm", ImVec2(W, bodyH), ImGuiChildFlags_Borders); sectionTitle("F I L E   A C C E S S"); ImGui::Spacing();
            ImGui::TextWrapped("X DiVE Mod Loader needs \"All files access\" to read your mods and to let you pick its folder.\nTap the button, switch on \"Allow access to manage all files\" for X DiVE Mod Loader, then come back.");
            ImGui::Spacing(); if (primaryButton("Allow file access", ImVec2(px(300), px(50)))) javaCall("askAllFiles", false); ImGui::EndChild(); }
        else if (g_view == DASH) dashboard(W, bodyH); else if (g_view == MODS) modsView(W, bodyH); else if (g_view == PICK) pickerView(W, bodyH); else if (g_view == ONLINE) { ImGui::PushStyleColor(ImGuiCol_ChildBg, rgb(0, 0, 0, 0)); ImGui::BeginChild("onlinepage", ImVec2(W, bodyH), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar); ImGui::PopStyleColor(); onlineView(W, bodyH); ImGui::EndChild(); }   // fixed height: keeps the footer in place
        else settingsView(W, bodyH);
        // footer: divider, version (bottom-left), START (bottom-right)
        ImVec2 fp = ImGui::GetCursorScreenPos(); ImGui::GetWindowDrawList()->AddLine(ImVec2(fp.x, fp.y + px(8)), ImVec2(fp.x + W, fp.y + px(8)), ImGui::GetColorU32(C_ACCENT_DIM), px(1.5f));
        int on = 0; { std::lock_guard<std::mutex> lk(g_mx); for (auto& m : g_mods) on += m.on; }
        ImGui::SetCursorScreenPos(ImVec2(fp.x, fp.y + px(24)));
        { std::string room; { std::lock_guard<std::mutex> lk(g_mx); if (g_net.inRoom) room = g_net.room["name"].str(); }
          if (!room.empty()) ImGui::TextColored(C_GLOW, "Online: %s", room.c_str()); else ImGui::TextColored(C_MUTED, "%d mod%s enabled", on, on == 1 ? "" : "s"); }
        ImGui::SetCursorScreenPos(ImVec2(fp.x + px(2), fp.y + footer - ImGui::GetTextLineHeight() - px(2))); ImGui::TextColored(C_MUTED, "v%s", XD_VERSION);
        ImGui::SetCursorScreenPos(ImVec2(fp.x + W - px(240), fp.y + px(18)));
        if (primaryButton(g_busy ? "STARTING..." : g_net.inRoom ? "START ONLINE" : "START", ImVec2(px(240), px(50)), g_rootOk && !g_busy && g_view != PICK && !g_set.root.empty())) startGame();
        runPopup(W);
        ImGui::End();
        ImGui::Render(); int fw, fh; SDL_GetWindowSizeInPixels(win, &fw, &fh); glViewport(0, 0, fw, fh); glClearColor(C_BG.x, C_BG.y, C_BG.z, 1); glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData()); SDL_GL_SwapWindow(win);
        { static bool closed = false; std::lock_guard<std::mutex> lk(g_mx); if (g_set.closeAfterStart && g_run.done && g_run.ok && !closed) { closed = true; quit = true; } }
    }
    ImGui_ImplOpenGL3_Shutdown(); ImGui_ImplSDL3_Shutdown(); ImGui::DestroyContext(); SDL_GL_DestroyContext(gl); SDL_DestroyWindow(win); SDL_Quit(); return 0;
}
