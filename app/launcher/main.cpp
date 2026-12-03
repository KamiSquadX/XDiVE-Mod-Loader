// X DiVE Mod Loader: launcher UI (SDL3 + Dear ImGui), styled after the recomp-ui launcher.
// Lists the Tangerine mods in <chosen folder>/XDiVEModLoader/mods, lets the player enable them, and starts
// X DiVE Offline with the selected mods through the root worker (libxdtool.so).
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_opengles2.h>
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
#include <deque>
#include <functional>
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
#define XD_VERSION "0.0.7alpha"
#endif

// ---------------------------------------------------------------- theme (recomp-ui default)
static ImVec4 rgb(float r, float g, float b, float a = 1) { return ImVec4(r, g, b, a); }
static const ImVec4 C_BG = rgb(0.043f, 0.055f, 0.086f), C_PANEL = rgb(0.078f, 0.102f, 0.157f), C_PANEL_H = rgb(0.125f, 0.165f, 0.243f), C_CONTROL = rgb(0.102f, 0.133f, 0.196f),
    C_BORDER = rgb(0.169f, 0.208f, 0.290f), C_ACCENT = rgb(0.604f, 0.361f, 1.0f), C_ACCENT_DIM = rgb(0.431f, 0.247f, 0.812f), C_TEXT = rgb(0.925f, 0.933f, 0.965f),
    C_MUTED = rgb(0.529f, 0.565f, 0.659f), C_OK = rgb(0.32f, 0.85f, 0.55f), C_WARN = rgb(1.0f, 0.72f, 0.30f), C_BAD = rgb(1.0f, 0.40f, 0.42f), C_GLOW = rgb(0.35f, 0.85f, 0.95f);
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
    if (p == 0) { dup2(a[0], 0); dup2(b[1], 1); dup2(b[1], 2); for (int fd = 3; fd < 1024; fd++) close(fd); execlp("su", "su", (char*)nullptr); execl("/system/bin/su", "su", (char*)nullptr); execl("/system/xbin/su", "su", (char*)nullptr); _exit(127); }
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
static bool g_filesOk = false, g_hasSu = false;
static bool findSu() { for (const char* d : {"/system/bin/su", "/system/xbin/su", "/sbin/su", "/debug_ramdisk/su", "/su/bin/su", "/system_ext/bin/su", "/vendor/bin/su"}) { struct stat st; if (stat(d, &st) == 0) return true; } return false; }

// ---------------------------------------------------------------- state
struct Mod { std::string id, name, author, version, desc; bool code = false, converted = false, on = false; };
static std::vector<Mod> g_mods; static std::mutex g_mx; static std::atomic<bool> g_busy{false}, g_scanning{false};
static std::string g_rootState = "Reading the mods folder...";  static bool g_rootOk = false;
enum View { DASH, MODS, SETTINGS, PICK }; static View g_view = DASH; static int g_sel = 0; static char g_search[128];
struct RunState { std::vector<std::string> log; std::string step, scriptOut; int prog = 0, total = 0; bool done = false, ok = false, show = false, finished = false, script = false, scriptRan = false; std::vector<std::string> problems; } g_run;
struct Settings { bool saveProtection = false, closeAfterStart = false, verboseLog = false; std::string root; int startMethod = 0; } g_set;   // startMethod: 0 auto, 1 root app (su), 2 Run script as root (Thor settings)   // root: the XDiVEModLoader folder (Android path)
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
    s += "],\"saveProtection\":" + std::string(g_set.saveProtection ? "true" : "false") + ",\"closeAfterStart\":" + (g_set.closeAfterStart ? "true" : "false") + ",\"verboseLog\":" + (g_set.verboseLog ? "true" : "false") + ",\"root\":" + jsonStr(g_set.root) + ",\"startMethod\":" + std::to_string(g_set.startMethod) + "}";
    FILE* fp = fopen(settingsPath().c_str(), "w"); if (fp) { fputs(s.c_str(), fp); fclose(fp); }
}
static std::set<std::string> loadSettings() {
    std::set<std::string> on; FILE* fp = fopen(settingsPath().c_str(), "r"); if (!fp) return on; std::string s; char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, fp)) > 0) s.append(b, n); fclose(fp);
    json::V v; if (!json::parse(s, v)) return on; for (auto& e : v["enabled"].a) on.insert(e.str()); g_savedOn = on;
    g_set.saveProtection = v["saveProtection"].b; g_set.closeAfterStart = v["closeAfterStart"].b; g_set.verboseLog = v["verboseLog"].b; g_set.root = v["root"].str(); g_set.startMethod = (int)v["startMethod"].num(); return on;
}
static void rescan() {
    if (g_scanning.exchange(true)) return;
    std::thread([] {
        std::string root; { std::lock_guard<std::mutex> lk(g_mx); root = g_set.root; } if (root.empty()) { g_scanning = false; return; }
        std::string out; bool ok = runTool("scan --root " + shellQuote(root), [&](const std::string& l) { out += l; });
        std::lock_guard<std::mutex> lk(g_mx); std::set<std::string> on = loadSettings(); for (auto& m : g_mods) if (m.on) on.insert(m.id);
        json::V v; if (ok && json::parse(out, v) && v.t == json::ARR) { g_rootOk = true; g_rootState = "Mods folder ready";
            std::vector<Mod> mods; for (auto& e : v.a) { Mod m; m.id = e["id"].str(); m.name = e["name"].str(); m.author = e["author"].str(); m.version = e["version"].str(); m.desc = e["description"].str(); m.code = e["code"].b; m.converted = e["converted"].b; m.on = on.count(m.id) > 0; mods.push_back(m); }
            g_mods = mods; if (g_sel >= (int)g_mods.size()) g_sel = 0; }
        else { g_rootOk = false; g_rootState = "The mods folder could not be read. Check that file access is allowed, then tap Rescan.\n" + out.substr(0, 300); }
        g_scanning = false; }).detach();
}
static bool useScript() { return g_set.startMethod == 2 || (g_set.startMethod == 0 && !g_hasSu); }
static void runLine(const std::string& l) { auto& r = g_run;   // one line of the worker's START output (g_mx held)
    if (!l.compare(0, 5, "STEP ")) r.step = l.substr(5); else if (!l.compare(0, 9, "PROGRESS ")) { int a = 0, b = 0; if (sscanf(l.c_str() + 9, "%d %d", &a, &b) == 2) { r.prog = a; r.total = b; } }
    else if (!l.compare(0, 8, "PROBLEM ")) r.problems.push_back(l.substr(8)); else if (!l.compare(0, 5, "DONE ")) { r.step = l.substr(5); r.ok = true; r.finished = true; } else if (!l.compare(0, 6, "ERROR ")) { r.step = l.substr(6); r.ok = false; r.finished = true; }
    if (!l.compare(0, 15, "SCRIPT finished") && !r.finished) { r.finished = true; r.ok = false; r.step = "The start script ended before X DiVE started. See logs/script.txt in the loader folder."; }
    r.log.push_back(l); if (r.log.size() > 400) r.log.erase(r.log.begin()); }
static std::string startArgs(const std::string& modsFile) {
    std::string a = "start --root " + shellQuote(g_set.root) + " --mods-file " + shellQuote(modsFile) + " --lib " + shellQuote(g_libDir) + " --self-lib " + shellQuote(g_libDir);
    if (g_set.saveProtection) a += " --flag SAVEPROTECT"; return a; }
static bool writeText(const std::string& p, const std::string& t) { FILE* f = fopen(p.c_str(), "w"); if (!f) return false; fputs(t.c_str(), f); fclose(f); return true; }
static bool readAll(const std::string& p, std::string& t) { FILE* f = fopen(p.c_str(), "r"); if (!f) return false; t.clear(); char b[8192]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) t.append(b, n); fclose(f); return true; }
static std::atomic<int> g_waitGen{0};
static void startGame() {
    if (g_busy.exchange(true)) return;
    std::string list; { std::lock_guard<std::mutex> lk(g_mx); for (auto& m : g_mods) if (m.on) list += m.id + "\n"; g_run = RunState(); g_run.show = true; g_run.step = "Preparing"; }
    if (!useScript()) {   // a root app (Magisk, KernelSU, ...): run START directly
        std::string modsFile = g_dataDir + "/enabled.txt"; writeText(modsFile, list); chmod(modsFile.c_str(), 0644); chmod(g_dataDir.c_str(), 0711);
        std::string args = startArgs(modsFile);
        std::thread([args] {
            bool ok = runRoot(args, [](const std::string& l) { std::lock_guard<std::mutex> lk(g_mx); runLine(l); });
            { std::lock_guard<std::mutex> lk(g_mx); g_run.done = true; if (!ok && !g_run.finished) { g_run.ok = false; g_run.step = "Root access was refused or is not available. In Settings, set START to \"Run script as root\" if your device has that (AYN Thor)."; } }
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
    std::thread([newRoot, old, move] {
        std::string log; auto add = [&](const std::string& l) { log += l + "\n"; }; bool ok = true;
        if (move) ok = runTool("move " + shellQuote(old) + " " + shellQuote(newRoot), add);
        if (ok) ok = runTool("setup " + shellQuote(newRoot), add);
        { std::lock_guard<std::mutex> lk(g_mx); g_pk.busy = false;
          if (ok) { g_set.root = newRoot; saveSettings(); g_view = DASH; g_pk.status.clear(); } else g_pk.status = "This folder could not be used:\n" + log; }
        if (ok) rescan(); }).detach();
}
static void pickerView(float w, float h) {
    std::string go; bool use = false, mk = false;
    { std::lock_guard<std::mutex> lk(g_mx); Picker& k = g_pk; float top = ImGui::GetCursorPosY();
    ImGui::PushFont(g_bold); ImGui::Text("%s", k.first ? "Where should the mod loader keep its files?" : "Change the loader folder"); ImGui::PopFont();
    ImGui::TextColored(C_MUTED, "Open a folder, then tap Use This Folder. An XDiVEModLoader folder is made inside it, with mods, config, saves and logs.");
    std::string dest = loaderFolderFor(k.path); bool moveLine = (!k.first && !g_set.root.empty() && dest != g_set.root) || (k.first && dest != kLegacyRoot);
    int lines = 1 + (moveLine ? 1 : 0) + (k.status.empty() ? 0 : 1 + (int)std::count(k.status.begin(), k.status.end(), (char)10));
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
    if (g_view == DASH) { ImGui::SetCursorScreenPos(ImVec2(p.x + w - bw * 2 - px(10), y)); if (ImGui::Button("Settings", ImVec2(bw, 0))) g_view = SETTINGS; ImGui::SameLine(); if (ImGui::Button("Mods", ImVec2(bw, 0))) g_view = MODS; }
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
    ImGui::TextColored(C_MUTED, "START uses:"); ImGui::SameLine(); ImGui::TextWrapped("%s", useScript() ? "Run script as root (device settings)" : "root app"); ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
    ImGui::TextColored(C_MUTED, "Mods folder"); ImGui::TextWrapped("%s/mods", pretty(g_set.root).c_str()); ImGui::Spacing();
    ImGui::TextColored(C_MUTED, "Installed mods"); ImGui::Text("%d found, %d enabled", (int)g_mods.size(), on); ImGui::Spacing();
    if (ImGui::Button(g_scanning ? "Scanning..." : "Rescan mods folder", ImVec2(-1, 0))) rescan();
    ImGui::EndChild(); ImGui::SameLine();
    ImGui::BeginChild("how", ImVec2(0, h), ImGuiChildFlags_Borders); dragScroll();
    sectionTitle("H O W   T O   A D D   M O D S"); ImGui::Spacing();
    ImGui::TextWrapped("1. Download PC mods (Tangerine / BepInEx format) from Nexus Mods.\n2. Copy each mod folder into %s/mods. Folders like BepInEx/mods/... work as they are. Put .cfg files in the config folder.\n3. Open Mods, switch on the ones you want, then press START.\n\nThe loader converts new mods for Android the first time (this can take a minute), installs them, and starts X DiVE with them loaded. Switching a mod off and pressing START removes it again.", pretty(g_set.root).c_str());
    ImGui::Spacing(); if (code) ImGui::TextColored(C_WARN, "%d enabled mod(s) contain PC code (.dll). Their data loads, but their custom code needs an Android port.", code);
    if (!g_run.log.empty() && !g_run.show) { ImGui::Spacing(); sectionTitle("L A S T   S T A R T"); ImGui::TextColored(g_run.ok ? C_OK : C_BAD, "%s", g_run.step.c_str()); for (auto& p : g_run.problems) ImGui::TextColored(C_WARN, "- %s", p.c_str()); }
    ImGui::EndChild();
}
static void modsView(float w, float h) {
    std::lock_guard<std::mutex> lk(g_mx);
    if (ImGui::Button(g_scanning ? "Scanning..." : "Rescan")) rescan(); ImGui::SameLine(); if (ImGui::Button("Enable all")) { for (auto& m : g_mods) m.on = true; saveSettings(); }
    ImGui::SameLine(); if (ImGui::Button("Disable all")) { for (auto& m : g_mods) m.on = false; saveSettings(); }
    ImGui::SameLine(); ImGui::SetNextItemWidth(px(360)); ImGui::InputTextWithHint("##s", "Search mods...", g_search, sizeof g_search);
    float lw = w * 0.42f, lh = h - ImGui::GetFrameHeightWithSpacing();
    ImGui::BeginChild("list", ImVec2(lw, lh), ImGuiChildFlags_Borders); dragScroll();
    if (g_mods.empty()) ImGui::TextWrapped("%s", g_rootOk ? ("No mods yet. Copy PC mod folders into " + pretty(g_set.root) + "/mods, then tap Rescan.").c_str() : g_rootState.c_str());
    std::string group;
    for (int i = 0; i < (int)g_mods.size(); i++) { Mod& m = g_mods[i];
        std::string hay = m.name + " " + m.id; std::string q = g_search; auto lo = [](std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }; if (!q.empty() && lo(hay).find(lo(q)) == std::string::npos) continue;
        std::string g = m.id.find('/') != std::string::npos ? m.id.substr(0, m.id.rfind('/')) : "Mods";
        if (g != group) { group = g; ImGui::PushStyleColor(ImGuiCol_Header, C_CONTROL); ImGui::Selectable(("  " + g).c_str(), true, ImGuiSelectableFlags_Disabled); ImGui::PopStyleColor(); }
        ImGui::PushID(i); if (ImGui::Checkbox("##on", &m.on)) { if (tapOk()) saveSettings(); else m.on = !m.on; } ImGui::SameLine();
        std::string label = m.name + "\n" + (m.version.empty() ? std::string("") : m.version + "  ") + (m.converted ? "ready" : "not converted yet") + (m.code ? "  (has PC code)" : "");
        if (ImGui::Selectable(label.c_str(), g_sel == i, 0, ImVec2(0, ImGui::GetTextLineHeight() * 2 + px(4))) && tapOk()) g_sel = i; ImGui::PopID(); }
    ImGui::EndChild(); ImGui::SameLine();
    ImGui::BeginChild("detail", ImVec2(0, lh), ImGuiChildFlags_Borders); dragScroll();
    if (g_sel < (int)g_mods.size()) { Mod& m = g_mods[g_sel];
        ImGui::PushFont(g_bold); ImGui::TextColored(C_ACCENT, "%s", m.name.c_str()); ImGui::PopFont(); ImGui::TextColored(C_MUTED, "%s", m.id.c_str());
        if (!m.version.empty()) ImGui::TextColored(C_MUTED, "Version %s", m.version.c_str()); if (!m.author.empty()) ImGui::TextColored(C_MUTED, "by: %s", m.author.c_str()); ImGui::Spacing();
        if (!m.desc.empty()) ImGui::TextWrapped("%s", m.desc.c_str()); ImGui::Spacing();
        ImGui::TextColored(m.on ? C_OK : C_MUTED, m.on ? "Enabled" : "Disabled");
        ImGui::TextColored(m.converted ? C_OK : C_MUTED, m.converted ? "Converted for Android" : "Will be converted when you press START");
        if (m.code) ImGui::TextWrapped("This mod includes PC code (.dll). Its tables, models and images load on Android, but its custom code does not run until an Android port exists.");
        if (ImGui::Button(m.on ? "Disable" : "Enable", ImVec2(px(160), 0))) { m.on = !m.on; saveSettings(); } }
    ImGui::EndChild();
}
static void settingsView(float w, float h) {
    ImGui::BeginChild("set", ImVec2(w, h), ImGuiChildFlags_Borders); dragScroll();
    sectionTitle("S A V E S"); ImGui::Spacing();
    if (ImGui::Checkbox("Save protection (experimental, off by default)", &g_set.saveProtection)) saveSettings();
    ImGui::TextColored(C_MUTED, "Reserved for a later version: keeps saves safe when modded items are equipped and a mod is removed."); ImGui::Spacing();
    sectionTitle("L A U N C H E R"); ImGui::Spacing();
    if (ImGui::Checkbox("Close the loader after X DiVE starts", &g_set.closeAfterStart)) saveSettings();
    if (ImGui::Checkbox("Show the full log while starting", &g_set.verboseLog)) saveSettings(); ImGui::Spacing();
    sectionTitle("S T A R T"); ImGui::Spacing();
    { const char* items[] = {"Automatic", "Root app (Magisk, KernelSU...)", "Run script as root (AYN Thor settings)"}; ImGui::SetNextItemWidth(px(460));
      if (ImGui::Combo("How START gets root", &g_set.startMethod, items, 3)) saveSettings();
      ImGui::TextColored(C_MUTED, "%s", g_hasSu ? "A root app was found on this device." : "No root app was found. START writes start.sh for your device's Run script as root option.");
      ImGui::Spacing(); }
    sectionTitle("F I L E S"); ImGui::Spacing();
    { std::string r = pretty(g_set.root); ImGui::TextColored(C_MUTED, "Loader folder"); ImGui::TextWrapped("%s", r.c_str());
      if (ImGui::Button("Change folder...", ImVec2(px(220), 0))) openPicker(false);
      ImGui::Spacing(); ImGui::TextWrapped("mods: PC mod folders\nconfig: .cfg files for code mods\nsaves: Steam save import (later version)\nlogs: last-start.log\ncache: converted mods (safe to delete)\nGame files replaced for icons are backed up next to the game and restored when you change mods."); }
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
        for (auto& p : g_run.problems) ImGui::TextColored(C_WARN, "%s", p.c_str());
        if (g_set.verboseLog || g_run.done) for (auto& l : g_run.log) ImGui::TextColored(C_MUTED, "%s", l.c_str()); if (!g_run.done) ImGui::SetScrollHereY(1.0f);
        ImGui::EndChild();
        if (g_run.done) { if (primaryButton("OK", ImVec2(-1, px(44)))) { g_run.show = false; ImGui::CloseCurrentPopup(); } }
        ImGui::EndPopup();
    }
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
    signal(SIGPIPE, SIG_IGN); loadSettings(); g_hasSu = findSu(); g_filesOk = javaCall("hasAllFiles", true); bool begun = false;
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
        else if (g_view == DASH) dashboard(W, bodyH); else if (g_view == MODS) modsView(W, bodyH); else if (g_view == PICK) pickerView(W, bodyH); else settingsView(W, bodyH);
        // footer: divider, version (bottom-left), START (bottom-right)
        ImVec2 fp = ImGui::GetCursorScreenPos(); ImGui::GetWindowDrawList()->AddLine(ImVec2(fp.x, fp.y + px(8)), ImVec2(fp.x + W, fp.y + px(8)), ImGui::GetColorU32(C_ACCENT_DIM), px(1.5f));
        int on = 0; { std::lock_guard<std::mutex> lk(g_mx); for (auto& m : g_mods) on += m.on; }
        ImGui::SetCursorScreenPos(ImVec2(fp.x, fp.y + px(24))); ImGui::TextColored(C_MUTED, "%d mod%s enabled", on, on == 1 ? "" : "s");
        ImGui::SetCursorScreenPos(ImVec2(fp.x + px(2), fp.y + footer - ImGui::GetTextLineHeight() - px(2))); ImGui::TextColored(C_MUTED, "v%s", XD_VERSION);
        ImGui::SetCursorScreenPos(ImVec2(fp.x + W - px(240), fp.y + px(18)));
        if (primaryButton(g_busy ? "STARTING..." : "START", ImVec2(px(240), px(50)), g_rootOk && !g_busy && g_view != PICK && !g_set.root.empty())) startGame();
        runPopup(W);
        ImGui::End();
        ImGui::Render(); int fw, fh; SDL_GetWindowSizeInPixels(win, &fw, &fh); glViewport(0, 0, fw, fh); glClearColor(C_BG.x, C_BG.y, C_BG.z, 1); glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData()); SDL_GL_SwapWindow(win);
        { static bool closed = false; std::lock_guard<std::mutex> lk(g_mx); if (g_set.closeAfterStart && g_run.done && g_run.ok && !closed) { closed = true; quit = true; } }
    }
    ImGui_ImplOpenGL3_Shutdown(); ImGui_ImplSDL3_Shutdown(); ImGui::DestroyContext(); SDL_GL_DestroyContext(gl); SDL_DestroyWindow(win); SDL_Quit(); return 0;
}
