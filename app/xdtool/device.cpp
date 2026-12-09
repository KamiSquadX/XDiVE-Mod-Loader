// Device side of xdtool (runs as root): find the game, convert and install the enabled mods, start the game,
// and load the mod library into it.
#ifndef _WIN32
#include "device.h"
#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/ptrace.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include "../../loader/json.h"
#include "convert.h"
#include "saves.h"

namespace dev {
using conv::listDir; using conv::isDir; using conv::makeDirs; using u::Bytes;
static Out g_out;
static void out(const std::string& s) { if (g_out) g_out(s); }
static std::string sh(const std::string& cmd) { std::string r; FILE* p = popen(cmd.c_str(), "r"); if (!p) return r; char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, p)) > 0) r.append(b, n); pclose(p); while (!r.empty() && (r.back() == '\n' || r.back() == '\r')) r.pop_back(); return r; }
static std::string ctxOf(const std::string& p) { char b[256] = {0}; ssize_t n = getxattr(p.c_str(), "security.selinux", b, sizeof b - 1); return n > 0 ? std::string(b, strnlen(b, n)) : std::string(); }
static void label(const std::string& p, const std::string& ctx) { if (!ctx.empty()) setxattr(p.c_str(), "security.selinux", ctx.c_str(), ctx.size() + 1, 0); }
static bool place(const std::string& from, const std::string& to, uid_t uid, gid_t gid, mode_t mode, const std::string& ctx) {
    Bytes b; if (!conv::readFile(from, b)) return false; unlink(to.c_str()); if (!conv::writeFile(to, b)) return false; chown(to.c_str(), uid, gid); chmod(to.c_str(), mode); label(to, ctx); return true; }
static void removeTree(const std::string& p) { if (isDir(p)) { for (auto& e : listDir(p)) removeTree(p + "/" + e); rmdir(p.c_str()); } else unlink(p.c_str()); }
static void ownTree(const std::string& p, uid_t uid, gid_t gid, const std::string& ctx) { chown(p.c_str(), uid, gid); label(p, ctx); if (isDir(p)) { chmod(p.c_str(), 0771); for (auto& e : listDir(p)) ownTree(p + "/" + e, uid, gid, ctx); } else chmod(p.c_str(), 0664); }

// ------------------------------------------------------------------ game
struct Game { std::string pkg, apkDir, libDir, dataDir, packDir, packCtx, extDir, extCtx, activity; uid_t uid = 0; gid_t extGid = 0; bool ok = false; };
static std::string findAssetpack(const std::string& d, int depth = 0) { if (depth > 6 || !isDir(d)) return ""; if (d.size() > 10 && d.compare(d.size() - 10, 10, "/assetpack") == 0) return d; for (auto& e : listDir(d)) { std::string r = findAssetpack(d + "/" + e, depth + 1); if (!r.empty()) return r; } return ""; }
static std::string findPackFile(const std::string& d, const std::string& name, int depth = 0) { if (depth > 7 || !isDir(d)) return "";
    std::string p = d + "/" + name; struct stat st; if (d.size() > 10 && d.compare(d.size() - 10, 10, "/assetpack") == 0) return stat(p.c_str(), &st) == 0 ? p : "";
    for (auto& e : listDir(d)) { std::string r = findPackFile(d + "/" + e, name, depth + 1); if (!r.empty()) return r; } return ""; }
static Game findGame(const std::string& pkg) {
    Game g; g.pkg = pkg; std::string p = sh("pm path " + pkg + " 2>/dev/null"); size_t a = p.find("package:"); if (a == std::string::npos) { out("ERROR X DiVE Offline (" + pkg + ") is not installed"); return g; }
    std::string base = p.substr(a + 8, p.find('\n', a) == std::string::npos ? std::string::npos : p.find('\n', a) - a - 8); g.apkDir = base.substr(0, base.rfind('/'));
    for (const char* abi : {"arm64", "x86_64"}) if (isDir(g.apkDir + "/lib/" + abi)) { g.libDir = g.apkDir + "/lib/" + abi; break; }
    g.dataDir = "/data/data/" + pkg; struct stat st; if (stat(g.dataDir.c_str(), &st)) { out("ERROR cannot read the game's data folder (is root granted?)"); return g; } g.uid = st.st_uid;
    std::string pk = g.dataDir + "/files/assetpacks"; g.packDir = findAssetpack(pk + "/package1"); if (g.packDir.empty()) g.packDir = findAssetpack(pk);
    if (g.packDir.empty()) { out("ERROR the game's downloaded data was not found. Start X DiVE once and let it download its data."); return g; }
    for (auto& e : listDir(g.packDir)) { g.packCtx = ctxOf(g.packDir + "/" + e); if (!g.packCtx.empty()) break; }
    g.extDir = "/data/media/0/Android/data/" + pkg + "/files"; if (!isDir(g.extDir)) { makeDirs(g.extDir); }
    if (stat(g.extDir.c_str(), &st) == 0) { g.extGid = st.st_gid; } g.extCtx = ctxOf(g.extDir);
    std::string act = sh("cmd package resolve-activity --brief " + pkg + " 2>/dev/null | tail -n 1"); g.activity = act.find('/') != std::string::npos ? act : pkg + "/com.unity3d.player.UnityPlayerActivity";
    g.ok = !g.libDir.empty(); if (!g.ok) out("ERROR the game's native library folder was not found");
    return g;
}

// ------------------------------------------------------------------ mods
static std::string lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
static bool looksLikeMod(const std::string& d) { for (const char* f : {"mod.json", "tables", "texttables", "assetbundleconfig.json", "assetremap.json", "fileremap.json", "bundles.json"}) if (!conv::findCI(d, f).empty()) return true; return false; }
static void scanDir(const std::string& root, const std::string& rel, std::vector<std::string>& out, int depth) {
    std::string d = rel.empty() ? root : root + "/" + rel; if (depth > 5) return;
    if (!rel.empty() && looksLikeMod(d)) { out.push_back(rel); return; }
    for (auto& e : listDir(d)) if (isDir(d + "/" + e)) scanDir(root, rel.empty() ? e : rel + "/" + e, out, depth + 1);
}
std::vector<std::string> findMods(const std::string& root) { std::vector<std::string> r; scanDir(root + "/mods", "", r, 0); return r; }
// Bundled mods: the app unpacks the collabs it ships with into cache/bundled/<collab>/ (out of the way of the player's mods folder).
// Their ids are "@<collab>/<mod>"; cache/bundled/<collab>/collab.json gives the collab's name and whether its code is ported.
// APK mods: mods already converted for Android (the loader's own output: bundles.json, bundles/, sounds/, Tables...),
// put in apkmods/ by the player. Their ids are "apk:<folder>"; START installs them as they are, without converting.
static bool isApk(const std::string& rel) { return rel.compare(0, 4, "apk:") == 0; }
// "~<pack>": a pack the app ships for online starts (cache/online/<pack>/, already in the made-for-Android format), never listed as a mod
static bool isOnlinePack(const std::string& rel) { return rel.compare(0, 1, "~") == 0; }
static std::string modDir(const std::string& root, const std::string& rel) { return isOnlinePack(rel) ? root + "/cache/online/" + rel.substr(1) : rel.compare(0, 1, "@") == 0 ? root + "/cache/bundled/" + rel.substr(1) : isApk(rel) ? root + "/apkmods/" + rel.substr(4) : root + "/mods/" + rel; }
static json::V collabInfo(const std::string& root, const std::string& rel) {
    json::V v; if (rel.compare(0, 1, "@") != 0) return v; std::string g = rel.substr(1, rel.find('/') - 1), s; if (conv::readText(root + "/cache/bundled/" + g + "/collab.json", s)) json::parse(s, v); return v; }
static void sigOf(const std::string& p, std::string& s) { struct stat st; if (stat(p.c_str(), &st)) return; if (S_ISDIR(st.st_mode)) { for (auto& e : listDir(p)) sigOf(p + "/" + e, s); } else s += p + ":" + std::to_string(st.st_size) + ":" + std::to_string((long long)st.st_mtime) + ";"; }
static std::string modSig(const std::string& dir) { std::string s; sigOf(dir, s); for (size_t q; (q = s.find(dir)) != std::string::npos;) s.erase(q, dir.size());   // same result whatever path the folder is seen through
    return u::md5hex(std::string("conv") + std::to_string(conv::kConverterVersion) + "|" + s); }   // the converter version, not the app version: an update reconverts only when the conversion changed
static std::string safeName(const std::string& rel) { std::string o; for (char c : rel) o += (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.') ? c : '_'; return o; }
static std::string jsonEsc(const std::string& s) { std::string o; for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if ((unsigned char)c < 0x20) o += ' '; else o += c; } return o; }

std::string realPath(std::string p);
std::string scanJson(const std::string& userRoot) {
    std::string root = realPath(userRoot); makeDirs(root + "/mods"); makeDirs(root + "/apkmods"); std::string j = "["; bool first = true;
    std::vector<std::string> all = findMods(root);
    { std::vector<std::string> r; scanDir(root + "/apkmods", "", r, 0); for (auto& x : r) all.push_back("apk:" + x); }
    for (auto& g : listDir(root + "/cache/bundled")) if (isDir(root + "/cache/bundled/" + g)) { std::vector<std::string> r; scanDir(root + "/cache/bundled/" + g, "", r, 0); for (auto& x : r) all.push_back("@" + g + "/" + x); }
    for (auto& rel : all) { std::string d = modDir(root, rel), name = rel.substr(rel.rfind('/') + 1), author, version, desc; std::string mj = conv::findCI(d, "mod.json"), s; json::V v;
        if (!mj.empty() && conv::readText(mj, s) && json::parse(s, v)) { if (!v["Name"].str().empty()) name = v["Name"].str(); author = v["Author"].str(); version = v["Version"].str(); desc = v["Description"].str(); }
        bool code = false; for (auto& e : listDir(d)) if (lower(e).size() > 4 && lower(e).substr(lower(e).size() - 4) == ".dll") code = true;
        json::V ci = collabInfo(root, rel); if (ci["ported"].b) code = false;   // the collab's code is ported into the mod library
        std::string cache = root + "/cache/conv/" + safeName(rel), done; bool conv = isApk(rel) || (conv::readText(cache + "/sig.txt", done) && done == modSig(d));
        j += std::string(first ? "" : ",") + "{\"id\":\"" + jsonEsc(rel) + "\",\"name\":\"" + jsonEsc(name) + "\",\"author\":\"" + jsonEsc(author) + "\",\"version\":\"" + jsonEsc(version) + "\",\"description\":\"" + jsonEsc(desc) + "\",\"code\":" + (code ? "true" : "false") + ",\"converted\":" + (conv ? "true" : "false") + ",\"group\":\"" + jsonEsc(ci["name"].str()) + "\",\"bundled\":" + (rel.compare(0, 1, "@") == 0 ? "true" : "false") + ",\"apk\":" + (isApk(rel) ? "true" : "false") + "}"; first = false; }
    return j + "]";
}

// ------------------------------------------------------------------ folders (the player picks where XDiVEModLoader lives)
// The launcher shows normal Android paths (/storage/emulated/0/..., /storage/XXXX-XXXX/...). Root works on the real folders
// behind them, which every root shell can see whatever mount namespace it gets.
std::string realPath(std::string p) {
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    if (getuid() != 0) { if (p == "/sdcard" || p.compare(0, 8, "/sdcard/") == 0) p = "/storage/emulated/0" + p.substr(7); return p; }   // the app itself: Android paths (All files access)
    if (access("/data/media/0", W_OK) != 0) return p;   // a root shell that may not use the real folders (SELinux): stay on Android paths
    if (p == "/sdcard" || p.compare(0, 8, "/sdcard/") == 0) p = "/storage/emulated/0" + p.substr(7);
    if (p.compare(0, 18, "/storage/emulated/") == 0) return "/data/media/" + p.substr(18);
    if (p.compare(0, 9, "/storage/") == 0) { std::string rest = p.substr(9), vol = rest.substr(0, rest.find('/')); if (!vol.empty() && vol != "self" && isDir("/mnt/media_rw/" + vol)) return "/mnt/media_rw/" + rest; }
    return p;
}
std::string volumesJson() {
    std::string j = "[{\"name\":\"Internal storage\",\"path\":\"/storage/emulated/0\"}";
    std::vector<std::string> v; for (auto& e : listDir("/storage")) if (e != "emulated" && e != "self" && isDir("/storage/" + e)) v.push_back(e);
    if (v.empty()) for (auto& e : listDir("/mnt/media_rw")) v.push_back(e);
    std::sort(v.begin(), v.end());
    for (auto& e : v) j += ",{\"name\":\"SD card / USB (" + jsonEsc(e) + ")\",\"path\":\"/storage/" + jsonEsc(e) + "\"}";
    return j + "]";
}
std::string dirsJson(const std::string& path) {
    std::string r = realPath(path); if (!isDir(r)) return "{\"error\":\"This folder cannot be opened\",\"dirs\":[]}";
    std::vector<std::string> d; for (auto& e : listDir(r)) if (!e.empty() && e[0] != '.' && isDir(r + "/" + e)) d.push_back(e);
    std::sort(d.begin(), d.end(), [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
    std::string j = "{\"dirs\":["; for (size_t i = 0; i < d.size(); i++) j += (i ? ",\"" : "\"") + jsonEsc(d[i]) + "\""; return j + "]}";
}
bool setupRoot(const std::string& userRoot) {
    std::string r = realPath(userRoot); bool ok = true;
    for (const char* s : {"mods", "apkmods", "config", "saves", "logs"}) ok = makeDirs(r + "/" + s) && ok;
    if (ok) conv::writeText(r + "/README.txt",
        "X DiVE Mod Loader folder\n\n"
        "mods/    put PC (Tangerine / BepInEx) mod folders here. BepInEx/mods/... layouts work as they are.\n"
        "apkmods/ put mods already converted for Android here (made with this loader); they are installed as they are.\n"
        "config/  .cfg settings files for code mods (BepInEx/config on PC). Used by code mods that have an Android port.\n"
        "saves/   for Steam save import (coming in a later version).\n"
        "logs/    last-start.log, send this if starting with mods fails.\n"
        "cache/   converted mods. Safe to delete; mods are converted again on the next START.\n");
    return ok;
}
static bool moveInto(const std::string& from, const std::string& to) {   // move a file or folder, merging into what is already there
    struct stat st; if (stat(to.c_str(), &st) != 0 && rename(from.c_str(), to.c_str()) == 0) return true;
    if (isDir(from)) { makeDirs(to); bool ok = true; for (auto& e : listDir(from)) ok = moveInto(from + "/" + e, to + "/" + e) && ok; if (ok) rmdir(from.c_str()); return ok; }
    if (stat(to.c_str(), &st) == 0) return true;                       // keep the copy already in the new folder
    Bytes b; if (!conv::readFile(from, b) || !conv::writeFile(to, b)) return false; unlink(from.c_str()); return true;
}
bool moveData(const std::string& fromUser, const std::string& toUser, Out o) {
    std::string a = realPath(fromUser), b = realPath(toUser); if (a == b) return true; if (!isDir(a)) { o("INFO nothing to move"); return true; }
    if (b.compare(0, a.size() + 1, a + "/") == 0) { o("ERROR the new folder is inside the old one"); return false; }
    bool ok = true; makeDirs(b);
    for (const char* s : {"mods", "config", "saves", "cache", "logs"}) if (isDir(a + "/" + s)) { o(std::string("INFO moving ") + s); ok = moveInto(a + "/" + s, b + "/" + s) && ok; }
    if (ok) { unlink((a + "/README.txt").c_str()); rmdir(a.c_str()); }   // the old folder goes once it is empty
    return ok;
}

// ------------------------------------------------------------------ library loading (ptrace)
static uintptr_t mapBase(int pid, const std::string& needle, std::string* path = nullptr) {
    char p[64]; snprintf(p, 64, "/proc/%d/maps", pid); FILE* f = fopen(p, "r"); if (!f) return 0; char l[1024]; uintptr_t r = 0;
    while (fgets(l, sizeof l, f)) { char* s = strchr(l, '/'); if (!s) continue; s[strcspn(s, "\n")] = 0; std::string sp = s; if (sp.size() < needle.size() || sp.compare(sp.size() - needle.size(), needle.size(), needle)) continue;
        unsigned long a, off; if (sscanf(l, "%lx-%*x %*s %lx", &a, &off) == 2 && off == 0) { r = a; if (path) *path = sp; break; } }
    fclose(f); return r;
}
static bool mapsHave(int pid, const char* what) { char p[64]; snprintf(p, 64, "/proc/%d/maps", pid); std::string s; return conv::readText(p, s) && s.find(what) != std::string::npos; }
static uint64_t elfSym(const std::string& file, const char* name) { // offset of an exported symbol (from the file's start, matches the mapping base)
    Bytes b; if (!conv::readFile(file, b) || b.size() < sizeof(Elf64_Ehdr)) return 0; auto* eh = (Elf64_Ehdr*)b.data(); if (eh->e_ident[EI_CLASS] != ELFCLASS64) return 0;
    auto* sh0 = (Elf64_Shdr*)(b.data() + eh->e_shoff); uint64_t loadBias = 0; auto* ph = (Elf64_Phdr*)(b.data() + eh->e_phoff);
    for (int i = 0; i < eh->e_phnum; i++) if (ph[i].p_type == PT_LOAD) { loadBias = ph[i].p_vaddr - ph[i].p_offset; break; }
    for (int i = 0; i < eh->e_shnum; i++) { if (sh0[i].sh_type != SHT_DYNSYM && sh0[i].sh_type != SHT_SYMTAB) continue; auto* syms = (Elf64_Sym*)(b.data() + sh0[i].sh_offset); const char* str = (const char*)b.data() + sh0[sh0[i].sh_link].sh_offset;
        for (size_t k = 0; k < sh0[i].sh_size / sizeof(Elf64_Sym); k++) if (syms[k].st_value && !strcmp(str + syms[k].st_name, name)) return syms[k].st_value - loadBias; }
    return 0;
}
static int poke(int pid, uintptr_t a, const void* d, size_t n) { for (size_t i = 0; i < n; i += 8) { long v = 0; memcpy(&v, (const char*)d + i, n - i < 8 ? n - i : 8); if (ptrace(PTRACE_POKEDATA, pid, (void*)(a + i), (void*)v)) return -1; } return 0; }
static int peek(int pid, uintptr_t a, void* o, size_t n) { for (size_t i = 0; i < n; i += 8) { errno = 0; long v = ptrace(PTRACE_PEEKDATA, pid, (void*)(a + i), 0); if (errno) return -1; memcpy((char*)o + i, &v, n - i < 8 ? n - i : 8); } return 0; }
#if defined(__aarch64__)
#include <asm/ptrace.h>
typedef struct user_pt_regs Regs;
static bool getRegs(int pid, Regs& r) { iovec v{&r, sizeof r}; return ptrace(PTRACE_GETREGSET, pid, (void*)NT_PRSTATUS, &v) == 0; }
static bool setRegs(int pid, Regs& r) { iovec v{&r, sizeof r}; return ptrace(PTRACE_SETREGSET, pid, (void*)NT_PRSTATUS, &v) == 0; }
static long callFn(int pid, const Regs& saved, uintptr_t fn, long a0, long a1, long a2) {
    Regs r = saved; r.sp = (saved.sp - 0x4000) & ~0xFull; r.pc = fn; r.regs[0] = a0; r.regs[1] = a1; r.regs[2] = a2; r.regs[30] = 0;
    if (!setRegs(pid, r) || ptrace(PTRACE_CONT, pid, 0, 0)) return -1;
    int st; while (waitpid(pid, &st, __WALL) == pid && WIFSTOPPED(st)) { Regs n; getRegs(pid, n); if (WSTOPSIG(st) == SIGSEGV && n.pc == 0) return (long)n.regs[0]; ptrace(PTRACE_CONT, pid, 0, (void*)(long)WSTOPSIG(st)); }
    return -2;
}
#elif defined(__x86_64__)
#include <sys/user.h>
typedef struct user_regs_struct Regs;
static bool getRegs(int pid, Regs& r) { return ptrace(PTRACE_GETREGS, pid, 0, &r) == 0; }
static bool setRegs(int pid, Regs& r) { return ptrace(PTRACE_SETREGS, pid, 0, &r) == 0; }
static long callFn(int pid, const Regs& saved, uintptr_t fn, long a0, long a1, long a2) {
    Regs r = saved; uintptr_t sp = ((saved.rsp - 0x4000) & ~15ul) - 8; long zero = 0; poke(pid, sp, &zero, 8); r.rsp = sp; r.rip = fn; r.rdi = a0; r.rsi = a1; r.rdx = a2; r.rax = 0; r.orig_rax = -1;
    if (!setRegs(pid, r) || ptrace(PTRACE_CONT, pid, 0, 0)) return -1;
    int st; while (waitpid(pid, &st, __WALL) == pid && WIFSTOPPED(st)) { Regs n; getRegs(pid, n); if (WSTOPSIG(st) == SIGSEGV && n.rip == 0) return (long)n.rax; ptrace(PTRACE_CONT, pid, 0, (void*)(long)WSTOPSIG(st)); }
    return -2;
}
#endif
static uintptr_t stackTop(const Regs& r) {
#if defined(__aarch64__)
    return r.sp;
#else
    return r.rsp;
#endif
}
// Real phones run native libraries straight from the APK (not unpacked), so /proc/<pid>/maps shows the APK file, not
// libil2cpp.so. Find where lib/arm64-v8a/<name> sits inside the game's APKs and match that against the mappings.
static std::string g_apkDir;
static bool zipEntry(const std::string& zip, const std::string& name, uint64_t& dataOff, uint64_t& size) {
    FILE* f = fopen(zip.c_str(), "rb"); if (!f) return false; bool ok = false;
    fseeko(f, 0, SEEK_END); off_t len = ftello(f); size_t tail = (size_t)std::min<off_t>(len, 70000); std::vector<uint8_t> t(tail);
    fseeko(f, len - (off_t)tail, SEEK_SET); if (fread(t.data(), 1, tail, f) == tail) {
        auto u16 = [](const uint8_t* q) { return (uint32_t)q[0] | (uint32_t)q[1] << 8; }; auto u32 = [](const uint8_t* q) { return (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24; };
        for (size_t i = tail - 22 + 1; i-- > 0;) if (u32(&t[i]) == 0x06054b50) {
            uint32_t cdSize = u32(&t[i + 12]), cdOff = u32(&t[i + 16]); std::vector<uint8_t> cd(cdSize); fseeko(f, cdOff, SEEK_SET);
            if (fread(cd.data(), 1, cdSize, f) != cdSize) break;
            for (size_t q = 0; q + 46 <= cdSize && u32(&cd[q]) == 0x02014b50;) { uint32_t nl = u16(&cd[q + 28]), el = u16(&cd[q + 30]), cl = u16(&cd[q + 32]);
                if (std::string((const char*)&cd[q + 46], nl) == name) { uint32_t lho = u32(&cd[q + 42]); size = u32(&cd[q + 24]); uint8_t lh[30]; fseeko(f, lho, SEEK_SET);
                    if (fread(lh, 1, 30, f) == 30) { dataOff = lho + 30 + u16(lh + 26) + u16(lh + 28); ok = true; } break; }
                q += 46 + nl + el + cl; }
            break; }
    }
    fclose(f); return ok;
}
static uintptr_t libAddr(int pid, const std::string& name) {   // an address inside the game's copy of <name>, or 0
    uintptr_t a = mapBase(pid, "/" + name); if (a) return a;
    char mp[64]; snprintf(mp, 64, "/proc/%d/maps", pid); std::string maps; if (!conv::readText(mp, maps)) return 0;
    for (auto& e : listDir(g_apkDir)) { if (e.size() < 4 || e.compare(e.size() - 4, 4, ".apk")) continue; std::string apk = g_apkDir + "/" + e; uint64_t off = 0, sz = 0;
        if (!zipEntry(apk, "lib/arm64-v8a/" + name, off, sz)) continue;
        size_t pos = 0; while (pos < maps.size()) { size_t nl = maps.find('\n', pos); if (nl == std::string::npos) nl = maps.size(); std::string l = maps.substr(pos, nl - pos); pos = nl + 1;
            size_t sl = l.find('/'); if (sl == std::string::npos || l.compare(sl, std::string::npos, apk) != 0) continue;
            unsigned long lo, hi, fo; char perm[8]; if (sscanf(l.c_str(), "%lx-%lx %7s %lx", &lo, &hi, perm, &fo) != 4) continue;
            if (fo + (hi - lo) > off && fo < off + sz) return lo; } }
    return 0;
}
// Ask the game to load <lib>. ARM64 devices: the linker's own loader, called as if from libil2cpp, so the library joins
// the game's namespace. x86_64 emulators: <lib> is the x86 shim that loads the ARM library through Java.
static bool loadInto(int pid, const std::string& lib) {
    std::string linkerPath; uintptr_t lb = mapBase(getpid(), "/linker64", &linkerPath); uintptr_t rb = mapBase(pid, linkerPath); uintptr_t caller = libAddr(pid, "libil2cpp.so");
    if (!lb || !rb) { out("PROBLEM the system linker was not found in the game process"); return false; }
    uint64_t off = elfSym(linkerPath, "__loader_dlopen"); if (!off) { out("PROBLEM the system linker has no __loader_dlopen"); return false; }
    uint64_t errOff = elfSym(linkerPath, "__loader_dlerror");
    if (!caller) caller = libAddr(pid, "libmain.so");
#if defined(__x86_64__)
    caller = mapBase(pid, "/libdl.so"); // emulator: the x86 shim belongs to the system namespace, like the tested injector
#endif
    if (ptrace(PTRACE_ATTACH, pid, 0, 0)) { out(std::string("PROBLEM cannot attach to the game: ") + strerror(errno)); return false; }
    int st; waitpid(pid, &st, __WALL); Regs saved; if (!getRegs(pid, saved)) { ptrace(PTRACE_DETACH, pid, 0, 0); out("PROBLEM cannot read the game's registers"); return false; }
    uintptr_t s = (stackTop(saved) - 0x8000) & ~0xFull; poke(pid, s, lib.c_str(), lib.size() + 1);
    long h = callFn(pid, saved, rb + off, (long)s, RTLD_NOW, (long)caller);
    std::string why; if (h == 0 && errOff) { long e = callFn(pid, saved, rb + errOff, 0, 0, 0); char m[512] = {0}; if (e > 0) peek(pid, e, m, 504); why = m; }
    setRegs(pid, saved); ptrace(PTRACE_DETACH, pid, 0, 0);
    out("INFO loader returned " + std::to_string(h));
    if (h == 0 || h == -1 || h == -2) { out("PROBLEM the game refused the mod library" + (why.empty() ? std::string() : ": " + why)); return false; }
    return true;
}

// ------------------------------------------------------------------ Steam saves
// The Android key names depend on the game's player id, so the mod library records them while the game runs
// (xdmods/savekeys.txt, kept as cache/savekeys.txt). Without them, the not-signed-in id "00000" is used when the
// game's slot list is found under it.
static std::map<std::string, std::string> androidKeys(const std::string& root, const std::string& xml) {
    std::map<std::string, std::string> k; std::string t; conv::readText(root + "/cache/savekeys.txt", t);
    size_t p = 0; while (p < t.size()) { size_t e = t.find('\n', p); if (e == std::string::npos) e = t.size(); std::string l = t.substr(p, e - p); p = e + 1; size_t sp = l.find(' '); if (sp != std::string::npos && l.compare(0, 6, "PLAYER")) k[l.substr(0, sp)] = l.substr(sp + 1); }
    if (k.count("BRIEF")) return k; k.clear();
    if (!xml.empty() && !saves::prefString(xml, saves::slotKey("BRIEF", "00000")).empty()) { k["BRIEF"] = saves::slotKey("BRIEF", "00000"); for (auto* sl : saves::kSlots) k[sl] = saves::slotKey(sl, "00000"); }
    return k; }
std::string steamSavesJson(const std::string& userRoot, const std::string& id) {
    std::string root = realPath(userRoot); saves::Steam s = saves::readSteam(root + "/saves", id); std::string t; conv::readText(root + "/cache/savekeys.txt", t);
    return saves::steamJson(s, t.find("BRIEF ") != std::string::npos); }
static void importSteam(const Options& o, const std::string& root, const Game& g) {
    out("STEP Importing Steam saves");
    std::string prefs = g.dataDir + "/shared_prefs/" + g.pkg + ".v2.playerprefs.xml", xml;
    if (!conv::readText(prefs, xml) || xml.find("</map>") == std::string::npos) { out("PROBLEM Steam saves not imported: X DiVE has no save file on this device yet. Play it once, then press START again."); return; }
    saves::Steam s = saves::readSteam(root + "/saves", o.steamId); if (s.slots.empty()) { out("PROBLEM Steam saves not imported: " + s.error); return; }
    auto ak = androidKeys(root, xml);
    if (!ak.count("BRIEF")) { out("PROBLEM Steam saves not imported yet: X DiVE has to run once with this loader version first (it tells the loader its save names). Play, close X DiVE, then press START again."); return; }
    char ts[32]; time_t now = time(nullptr); strftime(ts, sizeof ts, "%Y%m%d-%H%M%S", localtime(&now));
    std::string bdir = root + "/saves/backup", bname = std::string("android-saves-") + ts + ".xml"; makeDirs(bdir);
    if (!conv::writeText(bdir + "/" + bname, xml)) { out("PROBLEM Steam saves not imported: could not back up the current saves to saves/backup"); return; }
    conv::writeText(g.dataDir + "/xdmod-backup/" + bname, xml);
    int n = saves::applyToPrefs(s, o.importSlots, ak, xml, [](const std::string& m) { out("INFO saves: " + m); });
    if (!n) { out("PROBLEM no Steam save slot could be imported"); return; }
    std::string ctx = ctxOf(prefs); struct stat ps; stat(prefs.c_str(), &ps); std::string tmp = prefs + ".xdtmp";
    if (!conv::writeText(tmp, xml)) { out("PROBLEM Steam saves not imported: the game's save file could not be written"); return; }
    chown(tmp.c_str(), ps.st_uid, ps.st_gid); chmod(tmp.c_str(), ps.st_mode & 07777); label(tmp, ctx);
    if (rename(tmp.c_str(), prefs.c_str())) { unlink(tmp.c_str()); out("PROBLEM Steam saves not imported: the game's save file could not be replaced"); return; }
    unlink((prefs + ".bak").c_str());
    out("SAVES " + std::to_string(n) + " Steam save slot(s) imported. Your previous X DiVE saves on this device were backed up to saves/backup/" + bname);
}

// ------------------------------------------------------------------ start
static int pidOf(const std::string& pkg) { std::string p = sh("pidof " + pkg); return atoi(p.c_str()); }
static std::string now() { char b[32]; time_t t = time(nullptr); strftime(b, sizeof b, "%H:%M:%S", localtime(&t)); return b; }

// ------------------------------------------------------------------ saves that need switched-off mods
// The mod library lists the characters (C) and weapons (W) each mod adds that the game itself lacks (xdmods/newids.txt,
// kept here as cache/newids.txt). A save that owns or uses one of them while its mod is off stops X DiVE on its loading
// screen, so START warns first, or with save protection keeps those mods on for this start.
static void mergeNewIds(const std::string& root, const Game& g) {
    std::map<std::string, std::set<std::string>> all; std::string t;
    auto load = [&](const std::string& p, std::map<std::string, std::set<std::string>>& m) { std::string s; if (!conv::readText(p, s)) return; size_t a = 0;
        while (a < s.size()) { size_t e = s.find('\n', a); if (e == std::string::npos) e = s.size(); std::string l = s.substr(a, e - a); a = e + 1; size_t sp = l.find(' '); if (sp != std::string::npos) m[l.substr(0, sp)].insert(l.substr(sp + 1)); } };
    load(root + "/cache/newids.txt", all); std::map<std::string, std::set<std::string>> fresh; load(g.extDir + "/xdmods/newids.txt", fresh);
    for (auto& kv : fresh) all[kv.first] = kv.second;   // what the mod library saw last time replaces older entries for those mods
    std::string o; for (auto& kv : all) for (auto& e : kv.second) o += kv.first + " " + e + "\n"; conv::writeText(root + "/cache/newids.txt", o); }
static std::set<std::string> savedIds(const Game& g, const char* key) {   // ids after "<key>": in every save slot of the game's PlayerPrefs
    std::set<std::string> r; std::string xml; if (!conv::readText(g.dataDir + "/shared_prefs/" + g.pkg + ".v2.playerprefs.xml", xml)) return r;
    std::string k = std::string("\"") + key + "\":";
    for (auto& txt : saves::prefTexts(xml))
        for (size_t q = 0; (q = txt.find(k, q)) != std::string::npos; q += k.size()) { size_t a = q + k.size(), e = a; while (e < txt.size() && isdigit((unsigned char)txt[e])) e++; if (e > a) r.insert(txt.substr(a, e - a)); }
    return r; }
// Returns the switched-off mods the saves need (ids), each once.
static std::vector<std::string> modsSavesNeed(const std::string& root, const Game& g, const std::vector<std::string>& enabled) {
    std::string s; conv::readText(root + "/cache/newids.txt", s); if (s.empty()) return {};
    std::set<std::string> on; for (auto& e : enabled) on.insert(safeName(e));
    std::vector<std::string> all = findMods(root);
    { std::vector<std::string> r; scanDir(root + "/apkmods", "", r, 0); for (auto& x : r) all.push_back("apk:" + x); }
    for (auto& gr : listDir(root + "/cache/bundled")) if (isDir(root + "/cache/bundled/" + gr)) { std::vector<std::string> r; scanDir(root + "/cache/bundled/" + gr, "", r, 0); for (auto& x : r) all.push_back("@" + gr + "/" + x); }
    std::map<std::string, std::string> rel; for (auto& a : all) rel[safeName(a)] = a;
    std::map<std::string, std::vector<std::string>> offIds; std::set<std::string> onIds;   // "C 71" -> switched-off mods adding it; ids an enabled mod adds
    size_t a = 0; while (a < s.size()) { size_t e = s.find('\n', a); if (e == std::string::npos) e = s.size(); std::string l = s.substr(a, e - a); a = e + 1; size_t sp = l.find(' '); if (sp == std::string::npos) continue;
        std::string m = l.substr(0, sp), id = l.substr(sp + 1); if (on.count(m)) onIds.insert(id); else if (rel.count(m)) offIds[id].push_back(rel[m]); }
    std::set<std::string> chars = savedIds(g, "$ba"), cur = savedIds(g, "$b"), weapons = savedIds(g, "$fa"); chars.insert(cur.begin(), cur.end());
    std::vector<std::string> need; std::set<std::string> seen;
    for (auto& kv : offIds) { if (onIds.count(kv.first)) continue; std::string n = kv.first.substr(2); bool used = kv.first[0] == 'C' ? chars.count(n) > 0 : weapons.count(n) > 0;
        if (used) for (auto& r : kv.second) if (seen.insert(r).second) need.push_back(r); }
    return need; }
static std::string modName(const std::string& root, const std::string& rel) { std::string d = modDir(root, rel), mj = conv::findCI(d, "mod.json"), s; json::V v;
    if (!mj.empty() && conv::readText(mj, s) && json::parse(s, v) && !v["Name"].str().empty()) return v["Name"].str(); return rel.substr(rel.rfind('/') + 1); }

static FILE *g_log, *g_status;
int start(const Options& o, Out cb) {
    std::string root = realPath(o.root); setupRoot(o.root); makeDirs(root + "/cache");
    g_log = fopen((root + "/logs/last-start.log").c_str(), "w");
    if (!o.status.empty()) { g_status = fopen(o.status.c_str(), "a"); chmod(o.status.c_str(), 0644); struct stat ps; std::string dir = o.status.substr(0, o.status.rfind('/')); if (stat(dir.c_str(), &ps) == 0) { chown(o.status.c_str(), ps.st_uid, ps.st_gid); label(o.status, ctxOf(dir)); } }
    g_out = [cb](const std::string& s) { for (FILE* f : {g_log, g_status}) if (f) { fprintf(f, "%s\n", s.c_str()); fflush(f); } cb(s); };
    out("INFO X DiVE Mod Loader tool " XD_TOOL_VERSION);
    out("STEP Finding X DiVE Offline"); Game g = findGame(o.pkg); if (!g.ok) return 2; g_apkDir = g.apkDir;
    out("INFO game libraries: " + g.libDir); out("INFO game data: " + g.packDir);
    sh("am force-stop " + o.pkg);
    // backups of game files replaced for icons live with the game (so changing the loader folder never loses them)
    std::string bk = g.dataDir + "/xdmod-backup"; makeDirs(bk); chmod(bk.c_str(), 0700);
    for (auto& e : listDir(root + "/cache/backup")) { Bytes b; struct stat bs; if (stat((bk + "/" + e).c_str(), &bs) != 0 && conv::readFile(root + "/cache/backup/" + e, b)) conv::writeFile(bk + "/" + e, b); }
    // shader index, rebuilt when the game is updated
    conv::Stock stock{{g.dataDir + "/files/assetpacks"}, {}, bk}; for (auto& e : listDir(g.apkDir)) if (e.size() > 4 && e.compare(e.size() - 4, 4, ".apk") == 0 && e != "base.apk") stock.apks.push_back(g.apkDir + "/" + e);
    std::string idxPath = root + "/cache/shaders.idx", idxSig, want; struct stat st; if (stat((g.apkDir + "/base.apk").c_str(), &st) == 0) want = std::to_string(st.st_size) + ":" + std::to_string((long long)st.st_mtime);
    conv::ShaderIndex idx; conv::readText(idxPath + ".sig", idxSig);
    std::vector<std::string> enabled = o.mods;
    mergeNewIds(root, g);
    if (auto need = modsSavesNeed(root, g, enabled); !need.empty()) {
        bool protect = std::find(o.flags.begin(), o.flags.end(), "SAVEPROTECT") != o.flags.end();
        std::string names; for (auto& r : need) names += (names.empty() ? "" : ", ") + modName(root, r);
        if (protect) { for (auto& r : need) { enabled.push_back(r); out("KEPT " + r); } out("INFO save protection: kept on for this start, because your saves use their characters or weapons: " + names); }
        else if (!o.allowMissing) { for (auto& r : need) out("MISSING " + r + "\t" + modName(root, r));
            out("ERROR Your saves use characters or weapons from mods that are switched off: " + names + ". X DiVE would stop on its loading screen. Turn those mods back on, or start anyway."); return 4; }
        else out("PROBLEM started without mods your saves use: " + names); }
    if (!enabled.empty()) {
        if (idxSig != want || !idx.load(idxPath)) { out("STEP Reading the game's shaders (first run after install or update)"); if (!idx.build(stock, [](const std::string& s) { out("INFO " + s); })) { out("ERROR no shaders were found in the game's data"); return 3; } idx.save(idxPath); conv::writeText(idxPath + ".sig", want); }
    }
    // convert changed mods
    std::vector<std::string> convDirs, modDirs, convIds; int i = 0;
    for (auto& rel : enabled) { i++; std::string d = modDir(root, rel); if (!isDir(d)) { out("PROBLEM mod folder missing: " + rel); continue; }
        if (isApk(rel) || isOnlinePack(rel)) { out("PROGRESS " + std::to_string(i) + " " + std::to_string(enabled.size()) + " " + rel + " (made for Android)"); modDirs.push_back(d); convDirs.push_back(d); convIds.push_back(rel); continue; }
        std::string cache = root + "/cache/conv/" + safeName(rel), sig = modSig(d), have; modDirs.push_back(d); convDirs.push_back(cache); convIds.push_back(rel);
        if (conv::readText(cache + "/sig.txt", have) && have == sig) { out("PROGRESS " + std::to_string(i) + " " + std::to_string(enabled.size()) + " " + rel + " (already converted)"); continue; }
        out("STEP Converting " + rel); out("PROGRESS " + std::to_string(i) + " " + std::to_string(enabled.size()) + " " + rel); removeTree(cache);
        conv::Result r; conv::convertMod(d, cache, idx, r, [](const std::string& s) { out("INFO " + s); });
        if (collabInfo(root, rel)["ported"].b) r.problems.erase(std::remove_if(r.problems.begin(), r.problems.end(), [](const std::string& p) { return p.find("needs an Android port") != std::string::npos; }), r.problems.end());
        for (auto& p : r.problems) out("PROBLEM " + rel + ": " + p);
        conv::writeText(cache + "/problems.txt", [&] { std::string s; for (auto& p : r.problems) s += p + "\n"; return s; }()); conv::writeText(cache + "/sig.txt", sig); }
    // icons and other images for the whole set
    std::string sprites; if (!modDirs.empty()) { std::string sig; for (auto& d : modDirs) sig += modSig(d); sig = u::md5hex(sig + want); sprites = root + "/cache/sprites/" + sig;
        if (!isDir(sprites + "/bundles") || conv::findCI(sprites, "bundles.json").empty()) { out("STEP Adding mod icons to the game's image sets"); removeTree(root + "/cache/sprites"); conv::Result r; conv::buildSprites(modDirs, stock, sprites, r, [](const std::string& s) { out("INFO " + s); }); for (auto& p : r.problems) out("PROBLEM " + p); } }
    // save names recorded by the mod library last time (the folder is rebuilt below)
    { std::string k; if (conv::readText(g.extDir + "/xdmods/savekeys.txt", k) && k.find("BRIEF ") != std::string::npos) conv::writeText(root + "/cache/savekeys.txt", k); }
    { std::string gl; if (conv::readText(g.extDir + "/xdmods/game.log", gl) && !gl.empty()) conv::writeText(root + "/logs/last-game.log", gl); }   // the last game session's mod log
    if (!o.importSlots.empty()) importSteam(o, root, g);
    // install
    out("STEP Installing into the game"); std::string xm = g.extDir + "/xdmods", inst; std::set<std::string> old;
    if (conv::readText(xm + "/installed.txt", inst)) { size_t p = 0; while (p < inst.size()) { size_t e = inst.find('\n', p); if (e == std::string::npos) e = inst.size(); if (e > p) old.insert(inst.substr(p, e - p)); p = e + 1; } }
    for (auto& f : old) { if (f.compare(0, 2, "R ") == 0) { size_t sp = f.find(' ', 2); std::string target = f.substr(2, sp - 2), backup = f.substr(sp + 1);
            Bytes ob; if (conv::readFile(backup, ob) || conv::readFile(bk + "/" + backup.substr(backup.rfind('/') + 1), ob)) { std::string ctx = ctxOf(target); conv::writeFile(target, ob); chown(target.c_str(), g.uid, g.uid); chmod(target.c_str(), 0600); label(target, ctx.empty() ? g.packCtx : ctx); } }
        else unlink(f.c_str()); }
    removeTree(xm); makeDirs(xm); std::string list, enabledTxt; int files = 0;
    auto installMod = [&](const std::string& from, const std::string& id) {
        std::string to = xm + "/" + id; makeDirs(to);
        for (const char* t : {"Tables", "TextTables"}) if (isDir(from + "/" + t)) conv::copyTree(from + "/" + t, to + "/" + t);
        for (const char* f : {"bundles.json", "FileRemap.json"}) { Bytes b; if (conv::readFile(from + "/" + f, b)) conv::writeFile(to + "/" + f, b); }
        for (auto& b : listDir(from + "/bundles")) { std::string dst = g.packDir + "/" + b; if (place(from + "/bundles/" + b, dst, g.uid, g.uid, 0600, g.packCtx)) { list += dst + "\n"; files++; } else out("PROBLEM could not copy a bundle into the game: " + b); }
        for (auto& s : listDir(from + "/sounds")) { std::string dst = g.extDir + "/" + s; if (place(from + "/sounds/" + s, dst, g.uid, g.extGid, 0660, g.extCtx)) { list += dst + "\n"; files++; } }
        enabledTxt += id + "\n"; };
    for (size_t k = 0; k < convDirs.size(); k++) installMod(convDirs[k], safeName(convIds[k]));
    if (!sprites.empty() && isDir(sprites + "/replace")) { int rep = 0;
        for (auto& m : listDir(sprites + "/replace")) { std::string target = findPackFile(g.dataDir + "/files/assetpacks", m); if (target.empty()) { out("PROBLEM game file not found for an image set: " + m); continue; }
            std::string backup = bk + "/" + m; Bytes ob; if (!conv::readFile(backup, ob)) { if (!conv::readFile(target, ob) || !conv::writeFile(backup, ob)) { out("PROBLEM could not back up a game file: " + m); continue; } }
            std::string ctx = ctxOf(target); struct stat ts; stat(target.c_str(), &ts); if (place(sprites + "/replace/" + m, target, ts.st_uid, ts.st_gid, 0600, ctx)) { list += "R " + target + " " + backup + "\n"; rep++; } }
        out("INFO " + std::to_string(rep) + " game image sets updated (originals backed up)"); }
    if (!sprites.empty()) installMod(sprites, "_images");
    conv::writeText(xm + "/enabled.txt", enabledTxt); conv::writeText(xm + "/installed.txt", list);
    for (auto& f : o.flags) { size_t eq = f.find('='); if (eq == std::string::npos) conv::writeText(xm + "/" + f, ""); else if (f.find('/') > eq) conv::writeText(xm + "/" + f.substr(0, eq), f.substr(eq + 1)); }   // NAME or NAME=content (online.json)
    ownTree(xm, g.uid, g.extGid, g.extCtx);
    out("INFO " + std::to_string(files) + " files installed for " + std::to_string(convDirs.size()) + " mods");
    // library
    std::string libCtx; for (auto& e : listDir(g.libDir)) { libCtx = ctxOf(g.libDir + "/" + e); if (!libCtx.empty()) break; }
    std::string modLib = g.libDir + "/libxdmod.so", bootLib; bool emulated = g.libDir.find("/arm64") != std::string::npos && o.selfAbi == "x86_64";
    if (!place(o.libDir + "/libxdmod.so", modLib, 1000, 1000, 0755, libCtx)) { out("ERROR could not place the mod library in the game's folder"); return 4; }
    if (emulated) { bootLib = g.libDir + "/libxdboot.so"; if (!place(o.selfLibDir + "/libxdboot.so", bootLib, 1000, 1000, 0755, libCtx)) { out("ERROR could not place the loader shim"); return 4; } }
    if (o.noLaunch) { out("DONE installed (not started)"); return 0; }
    // launch
    out("STEP Starting X DiVE"); sh("am force-stop " + o.pkg); for (int t = 0; t < 100 && pidOf(o.pkg); t++) usleep(100000);
    sh("logcat -c 2>/dev/null"); sh("am start -n " + g.activity + " >/dev/null 2>&1");
    int pid = 0; bool ready = false;
    for (int t = 0; t < 1200 && !ready; t++) { usleep(100000); int p = pidOf(o.pkg); if (p != pid) { if (pid) out("INFO game process changed " + std::to_string(pid) + " -> " + std::to_string(p)); pid = p; } if (pid) ready = libAddr(pid, "libil2cpp.so") != 0; }
    if (!pid) { out("ERROR the game did not start"); return 5; }
    if (!ready) { out("ERROR the game did not finish starting"); return 5; }
    for (int t = 0; t < 120; t++) { std::string l = sh("logcat -d -s LicenseClient 2>/dev/null | grep -iE 'succeeded|failed|error' | tail -n 1"); if (!l.empty()) { out("INFO license: " + l.substr(l.rfind(':') + 1)); break; } usleep(250000); }
    // wait until the game's C# runtime is running, so the library never meets a half-started runtime: its metadata file is
    // mapped while it starts (2 s later it's up), or its own log lines show managed code. As early as that, so the mods are
    // in before the game builds its first screens (the online title must be the first title); the library itself then
    // waits for the game's managers.
    { int lt = -1, mt = -1; bool managed = false; for (int t = 0; t < 900 && !managed; t++) { std::string l = sh("logcat -d -s Unity:I IL2CPP:I 2>/dev/null | grep -E 'UnityEngine\.|Locale' | tail -n 3");
        if (mt < 0 && mapBase(pid, "global-metadata.dat")) mt = t; if (mt >= 0 && t - mt >= 8) managed = true;
        if (l.find("UnityEngine.") != std::string::npos) managed = true; else if (l.find("Locale") != std::string::npos && lt < 0) lt = t; if (lt >= 0 && t - lt > 80) managed = true; if (!managed) usleep(250000); if (!pidOf(o.pkg)) { out("ERROR the game closed while starting"); return 5; } }
      out(std::string("INFO game runtime ") + (managed ? "ready" : "not confirmed, continuing")); }
    sleep(1); if (pidOf(o.pkg) != pid) { pid = pidOf(o.pkg); if (!pid) { out("ERROR the game closed while starting"); return 5; } }
    out("STEP Loading mods into the game"); bool ok = loadInto(pid, emulated ? bootLib : modLib);
    if (!ok) { out("ERROR the mods could not be loaded. The game is running without mods."); return 6; }
    out("INFO mod library loaded at " + now()); out("DONE X DiVE started with " + std::to_string(convDirs.size()) + " mods"); return 0;
}
}  // namespace dev
#endif
