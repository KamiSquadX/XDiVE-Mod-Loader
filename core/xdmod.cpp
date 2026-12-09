#include <functional>
// X DiVE Mod Loader core (ARM64): loads Tangerine data mods into the running game through the il2cpp API.
// Mods: <game external files>/xdmods/<mod>/ (converted by the loader app). enabled.txt lists the mods to load.
// Rows and bundles are re-added whenever the game reloads its tables.
#include <android/log.h>
#include <dirent.h>
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <map>
#include <set>
#include <mutex>
#include <time.h>
#include <string>
#include <vector>
#include "../loader/json.h"
#define ROOT "/storage/emulated/0/Android/data/jp.co.capcom.rxdoff/files/xdmods"
#ifndef XD_VERSION
#define XD_VERSION "0.0.1alpha"
#endif
// every line also goes to xdmods/game.log (logcat drops old lines quickly; START copies it to logs/last-game.log)
static void L(const char* f, ...) {
    va_list a; va_start(a, f); char b[1024]; vsnprintf(b, sizeof b, f, a); va_end(a); __android_log_write(ANDROID_LOG_INFO, "XDMod", b);
    static std::mutex mx; static FILE* lf = nullptr; static bool tried = false; static long bytes = 0; std::lock_guard<std::mutex> lk(mx);
    if (!tried) { tried = true; lf = fopen("/storage/emulated/0/Android/data/jp.co.capcom.rxdoff/files/xdmods/game.log", "w"); }
    if (lf && bytes < 4 << 20) { struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); struct tm tm; localtime_r(&ts.tv_sec, &tm);
        bytes += fprintf(lf, "%02d:%02d:%02d.%03ld %s\n", tm.tm_hour, tm.tm_min, tm.tm_sec, ts.tv_nsec / 1000000, b); fflush(lf); } }
struct Obj; struct Klass; struct Method; struct Image; struct Domain; struct Assembly; struct Thread;
#define API(X) \
 X(Domain*, il2cpp_domain_get, ()) X(const Assembly**, il2cpp_domain_get_assemblies, (const Domain*, size_t*)) \
 X(const Image*, il2cpp_assembly_get_image, (const Assembly*)) X(Klass*, il2cpp_class_from_name, (const Image*, const char*, const char*)) \
 X(const Method*, il2cpp_class_get_method_from_name, (Klass*, const char*, int)) X(Klass*, il2cpp_class_get_parent, (Klass*)) \
 X(Klass*, il2cpp_object_get_class, (Obj*)) X(const char*, il2cpp_class_get_name, (Klass*)) X(Obj*, il2cpp_object_new, (Klass*)) \
 X(Obj*, il2cpp_string_new, (const char*)) X(void*, il2cpp_object_unbox, (Obj*)) X(Obj*, il2cpp_runtime_invoke, (const Method*, void*, void**, Obj**)) \
 X(void*, il2cpp_class_get_field_from_name, (Klass*, const char*)) X(void, il2cpp_field_static_get_value, (void*, void*)) X(void, il2cpp_field_get_value, (Obj*, void*, void*)) X(uint16_t*, il2cpp_string_chars, (Obj*)) X(int32_t, il2cpp_string_length, (Obj*)) X(Obj*, il2cpp_array_new, (Klass*, uintptr_t)) X(const char*, il2cpp_class_get_namespace, (Klass*)) X(const Method*, il2cpp_class_get_methods, (Klass*, void**)) X(const char*, il2cpp_method_get_name, (const Method*)) X(uint32_t, il2cpp_method_get_param_count, (const Method*)) X(const void*, il2cpp_method_get_param, (const Method*, uint32_t)) X(char*, il2cpp_type_get_name, (const void*)) X(Klass*, il2cpp_class_get_nested_types, (Klass*, void**)) X(void, il2cpp_gc_wbarrier_set_field, (Obj*, void**, void*)) X(void, il2cpp_field_set_value, (Obj*, void*, void*)) X(const void*, il2cpp_class_get_type, (Klass*)) X(Obj*, il2cpp_type_get_object, (const void*)) X(void, il2cpp_runtime_class_init, (Klass*)) X(Obj*, il2cpp_method_get_object, (const Method*, Klass*)) X(const Method*, il2cpp_method_get_from_reflection, (Obj*)) X(Thread*, il2cpp_thread_attach, (Domain*)) X(void, il2cpp_thread_detach, (Thread*))  X(const void*, il2cpp_field_get_type, (void*)) X(Klass*, il2cpp_class_from_type, (const void*)) X(void*, il2cpp_gchandle_new, (Obj*, bool)) X(void, il2cpp_gchandle_free, (void*))  X(uint32_t, il2cpp_method_get_flags, (const Method*, uint32_t*)) X(Klass*, il2cpp_method_get_class, (const Method*)) X(bool, il2cpp_method_is_generic, (const Method*))
#define X(r, n, a) static r(*n) a;
API(X)
#undef X
static Klass* cls(const char* name) {
    size_t n; auto as = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &n);
    for (size_t i = 0; i < n; i++) if (auto k = il2cpp_class_from_name(il2cpp_assembly_get_image(as[i]), "", name)) return k;
    return nullptr;
}
static const Method* find(Klass* k, const char* n, int c) { for (; k; k = il2cpp_class_get_parent(k)) if (auto m = il2cpp_class_get_method_from_name(k, n, c)) return m; return nullptr; }
static Obj* call(const Method* m, void* self, void** a, const char* w) {
    if (!m) { L("no method: %s", w); return nullptr; }
    Obj* ex = nullptr; Obj* r = il2cpp_runtime_invoke(m, self, a, &ex);
    if (ex) { L("exception in %s: %s", w, il2cpp_class_get_name(il2cpp_object_get_class(ex))); return nullptr; }
    return r;
}
static int count(Obj* d) { Obj* c = call(find(il2cpp_object_get_class(d), "get_Count", 0), d, nullptr, "Count"); return c ? *(int*)il2cpp_object_unbox(c) : -1; }
static bool slurp(const std::string& p, std::string& o) { FILE* f = fopen(p.c_str(), "rb"); if (!f) return false; char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) o.append(b, n); fclose(f); return true; }
static std::vector<std::string> list(const std::string& d) { std::vector<std::string> r; if (DIR* h = opendir(d.c_str())) { while (auto e = readdir(h)) if (e->d_name[0] != '.') r.push_back(e->d_name); closedir(h); } std::sort(r.begin(), r.end()); return r; }

static Obj* row(Klass* k, const json::V& v) {
    Obj* o = il2cpp_object_new(k); call(find(k, ".ctor", 0), o, nullptr, ".ctor");
    for (auto& kv : v.o) {
        auto s = find(k, ("set_" + kv.first).c_str(), 1); if (!s) continue;
        char c = kv.first[0]; void* a[1]; int32_t i; float f;
        if (c == 'n' || c == '#') { i = (int32_t)(int64_t)kv.second.num(); a[0] = &i; } else if (c == 'f') { f = (float)kv.second.num(); a[0] = &f; }
        else a[0] = il2cpp_string_new(kv.second.t == json::STR ? kv.second.s.c_str() : "null");
        call(s, o, a, kv.first.c_str());
    }
    return o;
}
static void* ffind(Klass*, const char*);
static Obj* fget(Obj*, const char*);
// Characters and weapons a mod adds that the game does not have (rows new to the game's table), written to xdmods/newids.txt
// as "<mod folder> C|W <id>". The loader keeps this list, so START can tell when a save uses a character or weapon whose
// mod is switched off (the game then stops on its loading screen).
static std::map<std::string, std::set<std::string>> g_newIds; static std::set<std::string> g_newIdsSeen;
static void writeNewIds() { std::string o; for (auto& m : g_newIds) for (auto& e : m.second) o += m.first + " " + e + "\n";
    FILE* f = fopen(ROOT "/newids.txt", "w"); if (f) { fputs(o.c_str(), f); fclose(f); } }
// Mods made for the online game (like the Street Fighter collab) sell their characters and cards in its old shop sheets,
// which X DiVE Offline never shows. Their rows move to the Offline home shop, where the other collabs sell theirs
// (same coin, same price): characters to HOMETOP_CHARACTER, cards to HOMETOP_CARD, packs and the rest to HOMETOP_ITEM.
static void shopToHome(json::V& r, const std::string& modDir) {
    json::V* sheet = nullptr; json::V* mainT = nullptr; json::V* subT = nullptr;
    for (auto& kv : r.o) { if (kv.first == "w_SHEET_NAME") sheet = &kv.second; else if (kv.first == "n_MAIN_TYPE") mainT = &kv.second; else if (kv.first == "n_SUB_TYPE") subT = &kv.second; }
    if (!sheet || !mainT || !subT || sheet->t != json::STR || sheet->s.compare(0, 11, "SHOP_SHEET_") != 0) return;
    int m = (int)mainT->num(); const char* to; int sub;
    if (m == 101) { to = "HOMETOP_CHARACTER"; sub = 1; } else if (m == 103) { to = "HOMETOP_CARD"; sub = 3; } else { to = "HOMETOP_ITEM"; sub = 2; }
    static std::set<std::string> told; if (told.insert(modDir).second) L("shop: %s sells in the online shop (%s); moved to the home shop", modDir.c_str(), sheet->s.c_str());
    sheet->s = to; mainT->t = json::NUM; mainT->n = 8; subT->t = json::NUM; subT->n = sub;
}
static void table(const char* mgr, const std::string& file, const std::string& name, bool text, bool dry) {
    Klass* mk = cls(mgr); Klass* rk = cls(text ? "LOCALIZATION_TABLE" : name.c_str());
    if (!mk || !rk) { L("%s: class missing", name.c_str()); return; }
    Obj* inst = call(find(mk, "get_Instance", 0), nullptr, nullptr, "get_Instance"); if (!inst) return;
    Obj* d = call(find(mk, ("get_" + name + "_DICT").c_str(), 0), inst, nullptr, name.c_str()); if (!d) return;
    std::string s; json::V v; if (!slurp(file, s) || !json::parse(s, v) || v.o.empty()) { L("bad json %s", file.c_str()); return; }
    Klass* dk = il2cpp_object_get_class(d); auto has = find(dk, "ContainsKey", 1); auto set = find(dk, "set_Item", 2);
    // the game keeps a merged second copy of some tables (items, shop, gacha, events)
    Obj* d2 = nullptr; if (!text) { Klass* xk = cls("ExtendDataHelper"); auto xg = xk ? il2cpp_class_get_method_from_name(xk, ("get_" + name + "_DICT").c_str(), 0) : nullptr; if (xg) { Obj* xi = call(find(xk, "get_Instance", 0), nullptr, nullptr, "ExtendDataHelper"); if (xi) d2 = call(xg, xi, nullptr, "merged"); if (d2 == d) d2 = nullptr; } }
    // general text is copied into LocalizationManager at startup
    Obj* lm = nullptr; Obj* lmDict = nullptr; const Method* lmText = nullptr; if (text && name == "LOCALIZATION_TABLE" && !dry) { Klass* lk = cls("LocalizationManager"); void* f = lk ? ffind(lk, "_instance") : nullptr; if (f) il2cpp_field_static_get_value(f, &lm); lmText = find(lk, "GetText", 1); if (lm) lmDict = fget(lm, "localizationDict"); if (!lmDict || !lmText) lm = nullptr; L("text cache: %s", lm ? "found" : "not found"); }
    int before = count(d), exist = 0, added = 0;
    const char* kind = name == "CHARACTER_TABLE" ? "C" : name == "WEAPON_TABLE" ? "W" : nullptr; bool record = kind && g_newIdsSeen.insert(file).second; bool newIds = false;
    std::string modDir = file.compare(0, strlen(ROOT) + 1, ROOT "/") == 0 ? file.substr(strlen(ROOT) + 1, file.find('/', strlen(ROOT) + 1) - strlen(ROOT) - 1) : std::string();
    for (auto& r : v.o[0].second.a) {
        int32_t id = (int32_t)r["n_ID"].num(); void* key = text ? (void*)il2cpp_string_new(r["w_KEY"].str().c_str()) : (void*)&id;
        void* ka[1] = {key}; Obj* h = call(has, d, ka, "ContainsKey"); bool there = h && *(bool*)il2cpp_object_unbox(h); if (there) exist++;
        if (record && !there && !modDir.empty()) { g_newIds[modDir].insert(std::string(kind) + " " + std::to_string(id)); newIds = true; }
        if (dry) continue;
        if (name == "SHOP_TABLE") shopToHome(r, modDir);
        Obj* ro = row(rk, r); void* a[2] = {key, ro}; call(set, d, a, "set_Item"); added++;
        if (d2) call(find(il2cpp_object_get_class(d2), "set_Item", 2), d2, a, "set_Item2");
        if (lm) { void* ga[1] = {ro}; Obj* txt = call(lmText, lm, ga, "GetText"); if (txt) { void* la[2] = {key, txt}; call(find(il2cpp_object_get_class(lmDict), "set_Item", 2), lmDict, la, "text cache"); } }
    }
    if (newIds) writeNewIds();
    if (d2) L("%s: merged copy now %d", name.c_str(), count(d2));
    L("%s: %d rows in game, mod has %zu (%d already exist)%s, now %d", name.c_str(), before, v.o[0].second.a.size(), exist, dry ? " [read-only]" : "", count(d));
}
static void* ffind(Klass* k, const char* n) { for (; k; k = il2cpp_class_get_parent(k)) if (void* f = il2cpp_class_get_field_from_name(k, n)) return f; return nullptr; }
static std::string str(Obj* s) { std::string o; if (s) { uint16_t* c = il2cpp_string_chars(s); for (int i = 0, n = il2cpp_string_length(s); i < n; i++) json::utf8(o, c[i]); } return o; }
static Obj* fget(Obj* o, const char* n) { void* f = ffind(il2cpp_object_get_class(o), n); Obj* v = nullptr; if (f) il2cpp_field_get_value(o, f, &v); else L("no field %s", n); return v; }
// bundle name -> bundles it needs (from the mod's AssetBundleConfig.json). The game only knows its own bundles' dependencies,
// so without this a mod effect that uses the game's materials loads without them and draws magenta.
static std::map<std::string, std::vector<std::string>> g_deps;
static void bundles(const std::string& file, bool dry) {
    std::string s; json::V v; if (!slurp(file, s)) return; if (!json::parse(s, v)) { L("bad %s", file.c_str()); return; }
    Klass* mk = cls("AssetsBundleManager"); Klass* ik = cls("AssetbundleId"); if (!mk || !ik) { L("bundle classes missing"); return; }
    void* f = ffind(mk, "_instance"); Obj* mgr = nullptr; if (f) il2cpp_field_static_get_value(f, &mgr); if (!mgr) { L("bundle manager not ready"); return; }
    Obj* d = fget(mgr, "dictBundleID"); if (!d) return; Klass* dk = il2cpp_object_get_class(d);
    Obj* sk = il2cpp_string_new("model/character/ch001_000"); void* ga[1] = {sk}; Obj* sample = call(find(dk, "get_Item", 1), d, ga, "sample"); std::string pkg;
    if (sample) { pkg = str(fget(sample, "package")); L("sample id: hash %s package '%s', %d bundles known", str(fget(sample, "hash")).c_str(), pkg.c_str(), count(d)); }
    auto ctor = il2cpp_class_get_method_from_name(ik, ".ctor", 5); if (!ctor) { L("AssetbundleId constructor changed"); return; }
    static bool shown = false; if (!shown) { shown = true; // how Android names sound files (read-only)
        Obj* en = nullptr; for (const char* fn : {"_entries", "entries"}) { void* ff = ffind(dk, fn); if (ff) { il2cpp_field_get_value(d, ff, &en); break; } }
        int left = 4; if (en) for (int i = 0, c = (int)*(uintptr_t*)((char*)en + 0x18); i < c && left; i++) { char* e = (char*)en + 0x20 + i * 24; Obj* k = *(Obj**)(e + 8); Obj* val = *(Obj**)(e + 16); if (!k || !val) continue; std::string ks = str(k); if (ks.find(".acb") != std::string::npos || ks.find("SE_") != std::string::npos || ks.find("VOICE") != std::string::npos) { L("sound id: '%s' hash %s package %s", ks.c_str(), str(fget(val, "hash")).c_str(), str(fget(val, "package")).c_str()); left--; } } else L("no entries field"); }
    Klass* bk = nullptr; size_t n; auto as = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &n);
    for (size_t i = 0; i < n && !bk; i++) bk = il2cpp_class_from_name(il2cpp_assembly_get_image(as[i]), "System", "Byte");
    int added = 0;
    for (auto& b : v["bundles"].a) {
        if (dry) continue;
        Obj* name = il2cpp_string_new(b["name"].str().c_str()); uint32_t crc = 0; int64_t size = (int64_t)b["size"].num(); Obj* id = il2cpp_object_new(ik);
        void* a[5] = {name, il2cpp_string_new(b["hash"].str().c_str()), &crc, &size, il2cpp_string_new("package1")}; call(ctor, id, a, "AssetbundleId");
        void* ka[1] = {il2cpp_array_new(bk, 1)}; call(find(ik, "set_Keys", 1), id, ka, "set_Keys"); // key {0}: file is stored plain
        void* sa[2] = {name, id}; call(find(dk, "set_Item", 2), d, sa, "dictBundleID"); added++;
        std::vector<std::string> ds; for (auto& x : b["deps"].a) ds.push_back(x.str());
        if (!b["depFiles"].a.empty()) {   // the game's files a mod bundle needs (worked out by the converter): their bundle names, from the game's list
            static std::map<std::string, std::string> byHash; if (byHash.empty()) { Obj* en = nullptr; for (const char* fn : {"_entries", "entries"}) { void* ff = ffind(dk, fn); if (ff) { il2cpp_field_get_value(d, ff, &en); break; } }
                if (en) for (int i = 0, c = (int)*(uintptr_t*)((char*)en + 0x18); i < c; i++) { char* e = (char*)en + 0x20 + i * 24; Obj* k = *(Obj**)(e + 8); Obj* val = *(Obj**)(e + 16); if (k && val) byHash[str(fget(val, "hash"))] = str(k); } }
            for (auto& x : b["depFiles"].a) { auto it = byHash.find(x.str()); if (it != byHash.end()) ds.push_back(it->second); } }
        if (!ds.empty()) g_deps[b["name"].str()] = ds;
    }
    L("bundles: added %d of %zu, now %d", added, v["bundles"].a.size(), count(d));
}
// ---- one-instruction override (only when xdmods/HOOK exists)
#include <sys/mman.h>
#include <link.h>
#include <dlfcn.h>
// The jumps a hook needs live in an "island" within branch range (+-128 MB) of the hooked code. First choice: the unused
// tail of the game library's own code segment (the rest of its last page), which is always in range. Only if that is too
// small: fresh memory mapped near the code, which can fail when the address space around the library is full (seen on the
// AYN Thor: no hook, no mods, and X DiVE stuck at 100% on a save that uses mod characters).
static uint8_t* g_island; static size_t g_used, g_islandSize; static bool g_islandInLib;
static bool caveFor(uintptr_t t) {
    Dl_info di; if (!dladdr((void*)t, &di) || !di.dli_fbase) return false;
    struct Q { uintptr_t base, t, start = 0, end = 0; } q{(uintptr_t)di.dli_fbase, t};
    dl_iterate_phdr([](dl_phdr_info* info, size_t, void* data) -> int { Q* q = (Q*)data; if ((uintptr_t)info->dlpi_addr != q->base) return 0;
        for (int i = 0; i < info->dlpi_phnum; i++) { const ElfW(Phdr)& ph = info->dlpi_phdr[i]; if (ph.p_type != PT_LOAD || !(ph.p_flags & PF_X)) continue;
            uintptr_t a = q->base + ph.p_vaddr, e = a + ph.p_memsz; if (q->t < a || q->t >= e) continue;
            uintptr_t pg = (uintptr_t)getpagesize(); q->start = (e + 15) & ~(uintptr_t)15; q->end = (e + pg - 1) & ~(pg - 1); }
        return 1; }, &q);
    static std::set<uintptr_t> taken; if (q.end < q.start + 256 || taken.count(q.start)) return false;   // a cave is used once: never written over again
    taken.insert(q.start); g_island = (uint8_t*)q.start; g_islandSize = q.end - q.start; g_islandInLib = true; g_used = 0; return true; }
static bool islandWrite(const std::function<void()>& w) {   // the library's own pages are read+execute: open them briefly
    if (!g_islandInLib) { w(); return true; }
    uintptr_t pg = (uintptr_t)getpagesize(), a = (uintptr_t)g_island & ~(pg - 1), e = ((uintptr_t)g_island + g_islandSize + pg - 1) & ~(pg - 1);
    if (mprotect((void*)a, e - a, PROT_READ | PROT_WRITE | PROT_EXEC)) return false; w(); mprotect((void*)a, e - a, PROT_READ | PROT_EXEC); return true; }
// A hook is a 16-byte jump near the game's code (the branch at the target reaches +-128 MB), and a 32-byte trampoline that
// may be anywhere (it jumps back by absolute address): the free space at the end of the game's code holds 56 jumps.
static uint8_t* g_tramp; static size_t g_trampUsed = 0x4000;
static uint32_t* trampSlot() {
    if (g_trampUsed + 32 > 0x4000) { void* p = mmap(nullptr, 0x4000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (p == MAP_FAILED) return nullptr; g_tramp = (uint8_t*)p; g_trampUsed = 0; }
    uint32_t* r = (uint32_t*)(g_tramp + g_trampUsed); g_trampUsed += 32; return r; }
static bool hook(void* tgt, void* repl, void** orig, const char* name) {
    uintptr_t t = (uintptr_t)tgt; if (!t) { L("hook %s: no address", name); return false; }
    if (!g_island && caveFor(t)) L("hooks: %zu bytes free at the end of the game's code", g_islandSize);
    if (g_island && (g_used + 16 > g_islandSize || (int64_t)((uintptr_t)g_island - t) >= 0x7000000 || (int64_t)((uintptr_t)g_island - t) <= -0x7000000)) { g_island = nullptr; g_islandInLib = false; }   // full or out of range: map one
    for (int64_t d = 0x10000; !g_island && d < 0x7000000; d += 0x10000) for (int s = -1; s <= 1 && !g_island; s += 2) {
        void* p = mmap((void*)((t & ~0xFFFFull) + s * d), 0x4000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) continue; int64_t far = (int64_t)((uintptr_t)p - t); if (far < 0x7000000 && far > -0x7000000) { g_island = (uint8_t*)p; g_islandSize = 0x4000; g_used = 0; } else munmap(p, 0x4000); }
    if (!g_island) { L("hook %s: no memory near target", name); return false; }
    uint32_t ins = *(uint32_t*)t; L("hook %s: target %lx first instruction %08x", name, (long)t, ins);
    bool pc = (ins & 0x1F000000) == 0x10000000 || (ins & 0x7C000000) == 0x14000000 || (ins & 0xFE000000) == 0x54000000 || (ins & 0x7E000000) == 0x34000000 || (ins & 0x7E000000) == 0x36000000 || (ins & 0x3B000000) == 0x18000000;
    if (pc) { L("hook %s: first instruction cannot be moved", name); return false; }
    auto emit = [](uint32_t* w, uintptr_t d) { w[0] = 0x58000051; w[1] = 0xD61F0220; __builtin_memcpy(w + 2, &d, 8); };
    uint32_t* j = (uint32_t*)(g_island + g_used); uint32_t* tr = trampSlot(); if (!tr) { L("hook %s: no memory for the trampoline", name); return false; }
    tr[0] = ins; tr[1] = 0xD503201F; emit(tr + 2, t + 4); __builtin___clear_cache((char*)tr, (char*)tr + 32);
    if (!islandWrite([&] { emit(j, (uintptr_t)repl); })) { L("hook %s: island not writable", name); return false; }
    g_used += 16; *orig = tr; __builtin___clear_cache((char*)j, (char*)j + 16);
    uintptr_t pg = t & ~0xFFFull; if (mprotect((void*)pg, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC)) { L("hook %s: page not writable", name); return false; }
    *(volatile uint32_t*)t = 0x14000000 | ((uint32_t)(((int64_t)((uintptr_t)j - t)) >> 2) & 0x3FFFFFF); __builtin___clear_cache((char*)t, (char*)t + 4);
    mprotect((void*)pg, 0x1000, PROT_READ | PROT_EXEC); L("hook %s: installed", name); return true;
}
#include "port.inc"
#include "mhr.inc"
#include "dmc.inc"
#include "sfv.inc"
// AssetsBundleManager.OnStartLoadSingleAsset: before a mod bundle loads, start loading the bundles it depends on (as Tangerine does on PC)
static Obj* (*o_LoadOne)(Obj*, Obj*, int, const Method*);
static bool g_logLoads = false;   // online sessions: log each bundle the game asks for (finds missing ones)
static Obj* h_LoadOne(Obj* self, Obj* name, int keep, const Method* m) {
    if (g_logLoads && name) { static std::set<std::string> seen; std::string n = str(name); if (seen.insert(n).second) L("load %s", n.c_str()); }
    if (name && !g_deps.empty()) { auto it = g_deps.find(str(name));
        if (it != g_deps.end()) { static std::set<std::string> told; if (told.insert(it->first).second) L("bundle %s: loading %zu dependencies", it->first.c_str(), it->second.size());
            try { static const Method* sc = M(K("UnityEngine.MonoBehaviour"), "StartCoroutine", 1, "IEnumerator");
                for (auto& d : it->second) { Obj* co = o_LoadOne(self, il2cpp_string_new(d.c_str()), 1, m); if (co && sc) invk(sc, self, "StartCoroutine", co); } }
            catch (...) { L("bundle %s: dependencies could not be loaded", it->first.c_str()); } } }
    return o_LoadOne(self, name, keep, m); }
static bool g_portsOn;
static std::vector<std::string> g_weaponAcb;
static void preloadSounds() { // main thread only: the game's own loader for sound banks it has no list entry for
    Klass* k = cls("AudioManager"); if (!k || g_weaponAcb.empty()) return; void* f = ffind(k, "_instance"); Obj* am = nullptr; if (f) il2cpp_field_static_get_value(f, &am); if (!am) { L("audio manager not ready"); return; }
    const Method* pm = M(k, "PreloadAtomSource", 2, ",Callback"); if (!pm) { L("no PreloadAtomSource(string, callback)"); return; }
    for (auto& n : g_weaponAcb) { void* ea[1] = {il2cpp_string_new(n.c_str())}; Obj* has = call(find(k, "IsAtomSourceExist", 1), am, ea, "IsAtomSourceExist"); if (has && *(bool*)il2cpp_object_unbox(has)) continue; void* pa[2] = {il2cpp_string_new(n.c_str()), nullptr}; call(pm, am, pa, n.c_str()); L("sound bank requested: %s", n.c_str()); }
}
static Obj* (*o_Factory)(int, int, const Method*);
static Obj* h_Factory(int character, int sub, const Method* m) { L("controller lookup: character %d sub %d", character, sub); preloadSounds(); if (g_portsOn && defById(character)) { g_pendingChar = character; return donorType(); } g_pendingChar = 0; return o_Factory(character, sub, m); }

// ---------------------------------------------------------------- frame rate
// The game's settings show a third FPS choice only on ROG phones (DeviceHelper.IsROGPhone gives the rate to offer).
// With FPS_<n> from the loader, every device answers "yes, offer <n>" (the display's highest refresh rate).
static int g_fps;
static bool (*o_IsROG)(int32_t*, const Method*);
static bool h_IsROG(int32_t* rate, const Method* m) { if (g_fps > 60) { if (rate) *rate = g_fps; return true; } return o_IsROG(rate, m); }
static int g_lastTarget = -1;
static Klass* clsNs(const char* ns, const char* name) { size_t n; auto as = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &n); for (size_t i = 0; i < n; i++) if (auto k = il2cpp_class_from_name(il2cpp_assembly_get_image(as[i]), ns, name)) return k; return nullptr; }
static void logTarget() { Klass* ak = clsNs("UnityEngine", "Application"); auto g = ak ? find(ak, "get_targetFrameRate", 0) : nullptr; Obj* r = g ? call(g, nullptr, nullptr, "targetFrameRate") : nullptr; int v = r ? *(int*)il2cpp_object_unbox(r) : -2; if (v != g_lastTarget) { L("frame rate target now %d", v); g_lastTarget = v; } }

// ---------------------------------------------------------------- save names (for Steam save import)
// The game names each save slot MD5("LOCAL-<slot>-<player id>"); the id is only known inside the game. Once the game has
// read its saves, the names it uses are written to xdmods/savekeys.txt for the loader (read-only for the game's data).
static std::string g_keysLast; static int g_keysTick;
static Obj* singleton(const char* name) { Klass* k = cls(name); void* f = k ? ffind(k, "_instance") : nullptr; Obj* o = nullptr; if (f) il2cpp_field_static_get_value(f, &o); return o; }
#include "online.inc"
static void saveKeys() {
    if (g_keysTick++ % 20) return;
    static std::string why; auto wait = [](const char* w) { if (why != w) { why = w; L("save names: waiting (%s)", w); } };
    Klass* k = cls("SaveLoadHelper"); Klass* ik = cls("SaveIndex"); if (!k || !ik) return wait("classes missing");
    Obj* h = singleton("SaveLoadHelper"); if (!h) return wait("no SaveLoadHelper yet"); if (!singleton("GooglePalyServiceHelper")) return wait("no Google Play helper yet");
    bool loaded = false; void* lf = ffind(k, "Loaded"); if (lf) il2cpp_field_get_value(h, lf, &loaded); if (!loaded) return wait("saves not read yet");
    auto mk = il2cpp_class_get_method_from_name(k, "MakeKey", 1); auto mb = il2cpp_class_get_method_from_name(k, "MakeBriefKey", 0); if (!mk || !mb) return wait("MakeKey missing");
    Obj* b = call(mb, nullptr, nullptr, "MakeBriefKey"); if (!b) return; std::string s = "BRIEF " + str(b) + "\n";
    for (const char* n : {"AUTO_SAVE", "SAVE_DATA_1", "SAVE_DATA_2", "SAVE_DATA_3", "SAVE_DATA_4", "SAVE_DATA_5"}) {
        void* f = il2cpp_class_get_field_from_name(ik, n); if (!f) return; int32_t v = 0; il2cpp_field_static_get_value(f, &v);
        void* a[1] = {&v}; Obj* key = call(mk, nullptr, a, "MakeKey"); if (!key) return; s += std::string(n) + " " + str(key) + "\n"; }
    if (s == g_keysLast) return; g_keysLast = s;
    FILE* f = fopen(ROOT "/savekeys.txt", "w"); if (f) { fputs(s.c_str(), f); fclose(f); L("save names recorded for Steam save import"); } else L("save names could not be written");
}

// ---------------------------------------------------------------- loader
struct Watch { std::string mgr, name, file; bool text; void* key; int32_t id; std::string skey; std::vector<int32_t> ids; std::vector<std::string> skeys; Obj* dict = nullptr; bool sentinelSet = false; };
static std::vector<Watch> g_watch; static std::vector<std::string> g_bundleFiles; static std::string g_bundleSentinel;
static std::vector<std::string> enabledMods() {
    std::string s; std::vector<std::string> all = list(ROOT), on;
    if (!slurp(ROOT "/enabled.txt", s)) { for (auto& m : all) { struct stat st; if (stat((std::string(ROOT "/") + m).c_str(), &st) == 0 && S_ISDIR(st.st_mode)) on.push_back(m); } return on; }
    size_t p = 0; while (p < s.size()) { size_t e = s.find('\n', p); if (e == std::string::npos) e = s.size(); std::string l = s.substr(p, e - p); while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back(); if (!l.empty() && l[0] != '#') on.push_back(l); p = e + 1; }
    return on;
}
static Obj* mgrInstance(const char* mgr) { Klass* mk = cls(mgr); return mk ? call(find(mk, "get_Instance", 0), nullptr, nullptr, mgr) : nullptr; }
static bool initialized(const char* mgr, const std::string& name) { // without forcing the game to load the table itself
    Obj* in = mgrInstance(mgr); if (!in) return false; void* f = ffind(il2cpp_object_get_class(in), ("_initialize" + name).c_str()); if (!f) return true; bool b = false; il2cpp_field_get_value(in, f, &b); return b;
}
static Obj* dictOf(const Watch& w) { Obj* in = mgrInstance(w.mgr.c_str()); return in ? call(find(cls(w.mgr.c_str()), ("get_" + w.name + "_DICT").c_str(), 0), in, nullptr, w.name.c_str()) : nullptr; }
static bool hasKey(Obj* d, const Watch& w, size_t i) { int32_t id = w.text ? 0 : w.ids[i]; void* ka[1] = {w.text ? (void*)il2cpp_string_new(w.skeys[i].c_str()) : (void*)&id}; Obj* h = call(find(il2cpp_object_get_class(d), "ContainsKey", 1), d, ka, "ContainsKey"); return h && *(bool*)il2cpp_object_unbox(h); }
static bool present(Watch& w) { // same table object, and (when the mod adds a new row) that row is still there
    Obj* d = dictOf(w); if (!d) return true; if (d != w.dict) return false;
    if (!w.sentinelSet) return true; return hasKey(d, w, 0);
}
static void pickSentinel(Watch& w) { // before applying: prefer a row the game does not have, so a reload is visible
    Obj* d = dictOf(w); w.dict = d; w.sentinelSet = false; if (!d) return; size_t n = w.text ? w.skeys.size() : w.ids.size();
    for (size_t i = 0; i < n; i++) if (!hasKey(d, w, i)) { if (w.text) std::swap(w.skeys[0], w.skeys[i]); else std::swap(w.ids[0], w.ids[i]); w.sentinelSet = true; return; }
}
static void sortWeapons() { Klass* eh = cls("EquipHelper"); Obj* e = eh ? call(find(eh, "get_Instance", 0), nullptr, nullptr, "EquipHelper") : nullptr; auto sm = eh ? find(eh, "SortWeaponList", 0) : nullptr; if (e && sm) call(sm, e, nullptr, "SortWeaponList"); }
static bool bundlesPresent() {
    if (g_bundleSentinel.empty()) return true; Klass* mk = cls("AssetsBundleManager"); void* f = mk ? ffind(mk, "_instance") : nullptr; Obj* mgr = nullptr; if (f) il2cpp_field_static_get_value(f, &mgr); if (!mgr) return true;
    Obj* d = fget(mgr, "dictBundleID"); if (!d) return true; void* ka[1] = {il2cpp_string_new(g_bundleSentinel.c_str())}; Obj* h = call(find(il2cpp_object_get_class(d), "ContainsKey", 1), d, ka, "ContainsKey"); return h && *(bool*)il2cpp_object_unbox(h);
}
static bool g_mhrWanted, g_dmcWanted, g_sfvWanted;
static bool g_ready, g_first = true, g_busy; static int g_frames;
static void tick() {
    int fixed = 0;
    if (!bundlesPresent() || g_first) { for (auto& b : g_bundleFiles) bundles(b, false); if (!g_first) L("bundle list was reloaded: mod bundles added again"); }
    bool weapons = false; bool ready = initialized("OrangeDataManager", "CHARACTER_TABLE");
    for (auto& w : g_watch) { if (!ready && !initialized(w.mgr.c_str(), w.name)) continue; if (w.dict && present(w)) continue; pickSentinel(w); if (!w.dict) continue; table(w.mgr.c_str(), w.file, w.name, w.text, false); fixed++; if (w.name == "WEAPON_TABLE") weapons = true; }
    if (weapons) sortWeapons();
    if (fixed && !g_first) L("tables were reloaded: %d mod tables added again", fixed);
    if (g_first && (g_mhrWanted || g_dmcWanted || g_sfvWanted || !g_weaponAcb.empty())) {
        if (g_mhrWanted || g_dmcWanted || g_sfvWanted) { if (g_mhrWanted) mhrRegister(); if (g_dmcWanted) dmcRegister(); if (g_sfvWanted) sfvRegister(); g_portsOn = portsInit(); if (g_portsOn && g_mhrWanted) mhrInit(); if (g_portsOn && g_sfvWanted) sfvInit();
            if (g_sfvWanted) L("Street Fighter collab characters: %s", g_portsOn ? "ready" : "NOT ready");
            if (g_mhrWanted) L("Monster Hunter collab characters: %s", g_portsOn ? "ready" : "NOT ready"); if (g_dmcWanted) L("Devil May Cry collab characters: %s", g_portsOn ? "ready" : "NOT ready"); }
        auto fm = find(cls("CharacterControlFactory"), "GetCharacterControlType", 2); if (fm) hook(*(void**)fm, (void*)h_Factory, (void**)&o_Factory, "GetCharacterControlType"); }
    if (g_first && !g_deps.empty()) { auto lm = find(cls("AssetsBundleManager"), "OnStartLoadSingleAsset", 2);
        if (lm) hook(*(void**)lm, (void*)h_LoadOne, (void**)&o_LoadOne, "AssetsBundleManager.OnStartLoadSingleAsset"); else L("bundle dependencies: OnStartLoadSingleAsset missing"); }
    if (g_fps) logTarget();
    saveKeys();
    if (g_onlineOn) onlineTick();
    if (g_first) L("mods loaded"); g_first = false;
}
static void (*o_Update)(Obj*, const Method*);
static void h_Update(Obj* self, const Method* m) { o_Update(self, m); if ((g_portsOn || g_onlineOn) && g_ready && !g_busy) { g_busy = true; if (g_portsOn) portTick(); if (g_onlineOn) onlineFrame(); g_busy = false; } if (!g_ready || g_busy || ++g_frames % 30) return; g_busy = true; tick(); g_busy = false; }

static void* run(void*) {
    L("X DiVE Mod Loader %s", XD_VERSION);
    void* il = nullptr; for (int i = 0; i < 600 && !(il = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD)); i++) usleep(100000);
    if (!il) { L("libil2cpp not reachable"); return nullptr; }
    bool ok = true;
#define X(r, n, a) n = (r(*) a)dlsym(il, #n); if (!n) { L("missing %s", #n); ok = false; }
    API(X)
#undef X
    if (!ok) return nullptr;
    // wait for the runtime and the game's managers; never create them ourselves
    for (int i = 0; i < 1200; i++) { if (il2cpp_domain_get()) break; usleep(100000); }
    Thread* t = il2cpp_thread_attach(il2cpp_domain_get());
    for (int i = 0; i < 1800; i++) { Klass* mk = cls("AssetsBundleManager"); void* f = mk ? ffind(mk, "_instance") : nullptr; Obj* m = nullptr; if (f) il2cpp_field_static_get_value(f, &m); if (m && fget(m, "dictBundleID")) break; usleep(200000); }
    for (auto& f : list(ROOT)) if (f.compare(0, 4, "FPS_") == 0) g_fps = atoi(f.c_str() + 4);
    if (g_fps > 60) { Klass* dh = cls("DeviceHelper"); auto m = dh ? find(dh, "IsROGPhone", 1) : nullptr; if (m && hook(*(void**)m, (void*)h_IsROG, (void**)&o_IsROG, "IsROGPhone")) L("frame rate: settings offer up to %d FPS", g_fps); else L("frame rate: could not add the %d FPS choice", g_fps); }
    onlineInit();
    std::vector<std::string> mods = enabledMods(); L("%zu mods enabled", mods.size());
    for (auto& m : mods) {
        std::string base = std::string(ROOT "/") + m; L("mod %s", m.c_str());
        g_bundleFiles.push_back(base + "/bundles.json");
        { std::string bj; json::V bv; if (g_bundleSentinel.empty() && slurp(base + "/bundles.json", bj) && json::parse(bj, bv) && !bv["bundles"].a.empty()) g_bundleSentinel = bv["bundles"].a[0]["name"].str(); }
        { std::string fj; json::V fv; if (slurp(base + "/FileRemap.json", fj) && json::parse(fj, fv)) for (auto& n : fv["ListFile"].a) { std::string nf = n["newFile"].str(); if (nf.size() > 4 && (nf.substr(nf.size() - 4) == ".acb" || nf.substr(nf.size() - 4) == ".ACB")) nf.resize(nf.size() - 4); if (!nf.empty() && nf.find('.') == std::string::npos) g_weaponAcb.push_back(nf); } }   // cue sheets, with or without ".acb" in the name
        for (int x = 0; x < 2; x++) { std::string dir = base + (x ? "/TextTables" : "/Tables");
            for (auto& f : list(dir)) if (f.size() > 5 && f != "PARAMETERS.json" && f.substr(f.size() - 5) == ".json") {
                std::string js; json::V v; if (!slurp(dir + "/" + f, js) || !json::parse(js, v) || v.o.empty() || v.o[0].second.a.empty()) continue;
                Watch w; w.mgr = x ? "OrangeTextDataManager" : "OrangeDataManager"; w.name = f.substr(0, f.size() - 5); w.file = dir + "/" + f; w.text = x; w.key = nullptr;
                for (auto& r : v.o[0].second.a) { w.ids.push_back((int32_t)r["n_ID"].num()); w.skeys.push_back(r["w_KEY"].str()); } g_watch.push_back(w); }
        }
        if (m.find("MonHunCollabRestored") != std::string::npos || m.find("MHR_") != std::string::npos) g_mhrWanted = true;   // Monster Hunter collab characters
        if (m.find("DmcCollabRestored") != std::string::npos) g_dmcWanted = true;
        if (m.find("SFVCollabRestored") != std::string::npos || m.find("SFighter_") != std::string::npos) g_sfvWanted = true;    // Street Fighter collab characters                                            // Devil May Cry collab characters
    }
    // everything that changes game data runs on the game's main thread (from a per-frame update), never alongside it
    g_ready = true;
    const char* hosts[][2] = {{"CriMonoBehaviourManager", "Update"}, {"UIManager", "Update"}, {"cInput", "Update"}};
    bool hooked = false;
    for (auto& h : hosts) { Klass* k = cls(h[0]); auto m = k ? find(k, h[1], 0) : nullptr; if (!m) continue; if (hook(*(void**)m, (void*)h_Update, (void**)&o_Update, h[0])) { hooked = true; L("main-thread work runs from %s.%s", h[0], h[1]); break; } }
    if (!hooked) L("ERROR no per-frame method could be used: mods not loaded");
    il2cpp_thread_detach(t); return nullptr;
}
static bool g_started;
static void start() { if (g_started) return; g_started = true; pthread_t th; pthread_create(&th, nullptr, run, nullptr); pthread_detach(th); }
extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM*, void*) { L("library loaded (java)"); start(); return JNI_VERSION_1_6; }
__attribute__((constructor)) static void xd_ctor() { L("library loaded"); start(); }
