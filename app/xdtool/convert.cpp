#include "convert.h"
#include <sys/stat.h>
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include "../../loader/json.h"
#include "textures.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "../third_party/stb/stb_image.h"
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define MKDIR(p) _mkdir(p)
#else
#include <dirent.h>
#define MKDIR(p) mkdir(p, 0775)
#endif

namespace conv {
using u::Bytes;
// ------------------------------------------------------------------ files
bool readFile(const std::string& p, Bytes& b) { FILE* f = fopen(p.c_str(), "rb"); if (!f) return false; fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n > 0) { b.resize(n); bool ok = fread(b.data(), 1, n, f) == (size_t)n; fclose(f); return ok; }
    b.clear(); uint8_t buf[65536]; size_t k; while ((k = fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + k); fclose(f); return true; } // /proc files report size 0
bool writeFile(const std::string& p, const Bytes& b) { FILE* f = fopen(p.c_str(), "wb"); if (!f) return false; bool ok = b.empty() || fwrite(b.data(), 1, b.size(), f) == b.size(); fclose(f); return ok; }
bool readText(const std::string& p, std::string& s) { Bytes b; if (!readFile(p, b)) return false; s.assign(b.begin(), b.end()); return true; }
bool writeText(const std::string& p, const std::string& s) { return writeFile(p, Bytes(s.begin(), s.end())); }
bool isDir(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && (st.st_mode & S_IFDIR); }
bool makeDirs(const std::string& p) { std::string cur; for (size_t i = 0; i <= p.size(); i++) { if (i == p.size() || p[i] == '/' || p[i] == '\\') { if (!cur.empty() && !isDir(cur)) MKDIR(cur.c_str()); } if (i < p.size()) cur += p[i]; } return isDir(p); }
std::vector<std::string> listDir(const std::string& d) {
    std::vector<std::string> r;
#ifdef _WIN32
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((d + "\\*").c_str(), &fd); if (h == INVALID_HANDLE_VALUE) return r;
    do { if (fd.cFileName[0] != '.') r.push_back(fd.cFileName); } while (FindNextFileA(h, &fd)); FindClose(h);
#else
    if (DIR* h = opendir(d.c_str())) { while (auto e = readdir(h)) if (e->d_name[0] != '.') r.push_back(e->d_name); closedir(h); }
#endif
    std::sort(r.begin(), r.end()); return r;
}
static std::string lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
std::string findCI(const std::string& dir, const std::string& name) { for (auto& e : listDir(dir)) if (lower(e) == lower(name)) return dir + "/" + e; return ""; }
bool copyTree(const std::string& from, const std::string& to) {
    if (!isDir(from)) return false; makeDirs(to); bool ok = true;
    for (auto& e : listDir(from)) { std::string a = from + "/" + e, b = to + "/" + e; if (isDir(a)) ok &= copyTree(a, b); else { Bytes d; ok &= readFile(a, d) && writeFile(b, d); } }
    return ok;
}
static bool isMd5Name(const std::string& n) { if (n.size() != 32) return false; for (char c : n) if (!isxdigit((unsigned char)c)) return false; return true; }
static std::string jsonEsc(const std::string& s) { std::string o; for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if ((unsigned char)c < 0x20) { char b[8]; snprintf(b, 8, "\\u%04x", c); o += b; } else o += c; } return o; }

// ------------------------------------------------------------------ stock bundles
static void walkPacks(const std::string& d, std::map<std::string, std::string>& out, int depth = 0) {
    if (depth > 8) return;
    for (auto& e : listDir(d)) { std::string p = d + "/" + e; if (isDir(p)) walkPacks(p, out, depth + 1); else if (isMd5Name(e) && d.size() >= 9 && d.compare(d.size() - 9, 9, "assetpack") == 0) out[e] = p; }
}
struct ZipEntry { std::string apk; uint32_t localOffset, size; };
static void zipIndex(const std::string& apk, std::map<std::string, ZipEntry>& out) {
    FILE* f = fopen(apk.c_str(), "rb"); if (!f) return; fseek(f, 0, SEEK_END); long n = ftell(f); long tail = std::min(n, 66000L); Bytes t(tail); fseek(f, n - tail, SEEK_SET); fread(t.data(), 1, tail, f);
    long eocd = -1; for (long i = tail - 22; i >= 0; i--) if (t[i] == 0x50 && t[i + 1] == 0x4b && t[i + 2] == 5 && t[i + 3] == 6) { eocd = i; break; }
    if (eocd < 0) { fclose(f); return; }
    u::Reader r(t.data() + eocd, 22); r.pos = 10; uint16_t count = r.u16(); uint32_t cdSize = r.u32(), cdOff = r.u32();
    Bytes cd(cdSize); fseek(f, cdOff, SEEK_SET); fread(cd.data(), 1, cdSize, f); fclose(f);
    u::Reader c(cd); for (int i = 0; i < count && c.pos + 46 <= cd.size(); i++) { c.pos += 10; uint16_t method = c.u16(); c.pos += 8; uint32_t csize = c.u32(), usize = c.u32(); uint16_t nl = c.u16(), el = c.u16(), cl = c.u16(); c.pos += 8; uint32_t lo = c.u32();
        std::string name((const char*)cd.data() + c.pos, nl); c.pos += nl + el + cl;
        if (method == 0 && csize == usize && name.find("assetpack/") != std::string::npos) { std::string base = name.substr(name.rfind('/') + 1); if (isMd5Name(base)) out[base] = {apk, lo, usize}; } }
}
static std::map<std::string, std::string> g_packs; static std::map<std::string, ZipEntry> g_zip; static bool g_indexed;
static void indexStock(const Stock& s) { if (g_indexed) return; g_indexed = true; for (auto& d : s.dirs) walkPacks(d, g_packs); for (auto& a : s.apks) zipIndex(a, g_zip); }
bool Stock::load(const std::string& n, Bytes& out) const {
    indexStock(*this);
    if (!originals.empty() && readFile(originals + "/" + n, out)) return true; auto p = g_packs.find(n); if (p != g_packs.end()) return readFile(p->second, out);
    auto z = g_zip.find(n); if (z == g_zip.end()) return false;
    FILE* f = fopen(z->second.apk.c_str(), "rb"); if (!f) return false; uint8_t lh[30]; fseek(f, z->second.localOffset, SEEK_SET); fread(lh, 1, 30, f);
    uint16_t nl = lh[26] | lh[27] << 8, el = lh[28] | lh[29] << 8; fseek(f, z->second.localOffset + 30 + nl + el, SEEK_SET); out.resize(z->second.size); bool ok = fread(out.data(), 1, out.size(), f) == out.size(); fclose(f); return ok;
}
std::vector<std::string> Stock::names() const { indexStock(*this); std::vector<std::string> r; for (auto& kv : g_packs) r.push_back(kv.first); for (auto& kv : g_zip) if (!g_packs.count(kv.first)) r.push_back(kv.first); return r; }
static bool openStock(const Stock& s, const std::string& n, u::Bundle& b, Bytes& key) {
    Bytes raw; if (!s.load(n, raw)) return false; key = u::xorKeyFor(raw); if (key.size() == 1 && key[0] == 0xFF) return false; u::xorWith(raw, key);
    try { b = u::Bundle::parse(raw); return true; } catch (const std::exception&) { return false; }
}

// ------------------------------------------------------------------ shader index
static std::string shaderName(const u::Val& v) { auto& vv = const_cast<u::Val&>(v); if (auto* pf = vv.get("m_ParsedForm")) if (auto* n = pf->get("m_Name")) return n->s; if (auto* n = vv.get("m_Name")) return n->s; return ""; }
bool ShaderIndex::build(const Stock& s, const Log& log) {
    shaders.clear(); cabs.clear(); haveType = false; std::map<int64_t, size_t> at; int files = 0;
    for (auto& n : s.names()) {
        u::Bundle b; Bytes key; if (!openStock(s, n, b, key)) continue; files++;
        for (auto& node : b.nodes) if (node.path.size() > 4 && lower(node.path.substr(0, 4)) == "cab-" && node.path.find('.') == std::string::npos) cabs[lower(node.path)] = n;
        for (auto& node : b.nodes) { if (!u::isSerializedNode(node)) continue; u::Serialized sf; try { sf = u::Serialized::parse(node.data); } catch (...) { continue; }
            for (auto& o : sf.objects) { if (sf.classOf(o) != 48) continue;
                auto it = at.find(o.pathId); if (it != at.end() && shaders[it->second].data.size() >= o.data.size()) continue;
                u::Val v; try { v = sf.read(o); } catch (...) { continue; }
                Entry e; e.pathId = o.pathId; e.name = shaderName(v); e.data = o.data;
                if (auto* deps = v.get("m_Dependencies")) for (auto& d : deps->items) { int64_t fid = d.at("m_FileID").num(), pid = d.at("m_PathID").num(); e.deps.push_back({fid ? (fid - 1 < (int64_t)sf.externals.size() ? sf.externals[fid - 1].path : std::string("?")) : std::string(), pid}); }
                if (!haveType) { type = sf.types[o.typeIndex]; haveType = true; }
                if (it != at.end()) shaders[it->second] = e; else { at[o.pathId] = shaders.size(); shaders.push_back(e); } } }
    }
    if (log) log("shader index: " + std::to_string(shaders.size()) + " shaders from " + std::to_string(files) + " game bundles");
    return haveType && !shaders.empty();
}
bool ShaderIndex::save(const std::string& path) const {
    u::Writer w; w.cstr("XDSHIDX2"); u::dumpBlob(w, type.node, 22); w.raw(type.oldHash.size() == 16 ? type.oldHash : Bytes(16)); w.u32((uint32_t)type.deps.size()); for (auto d : type.deps) w.u32(d);
    w.u32((uint32_t)shaders.size()); for (auto& e : shaders) { w.u64(e.pathId); w.cstr(e.name); w.u32((uint32_t)e.data.size()); w.raw(e.data); w.u32((uint32_t)e.deps.size()); for (auto& d : e.deps) { w.cstr(d.first); w.u64(d.second); } }
    w.u32((uint32_t)cabs.size()); for (auto& kv : cabs) { w.cstr(kv.first); w.cstr(kv.second); }
    return writeFile(path, w.b);
}
bool ShaderIndex::load(const std::string& path) {
    Bytes b; if (!readFile(path, b)) return false;
    try { u::Reader r(b); if (r.cstr() != "XDSHIDX2") return false;   // older indexes have no CAB list: rebuilt type = u::SType(); type.classId = 48; type.node = u::parseBlob(r, 22); type.hasNode = true; type.oldHash = r.bytes(16); uint32_t dc = r.u32(); for (uint32_t i = 0; i < dc; i++) type.deps.push_back(r.i32());
        uint32_t n = r.u32(); shaders.clear(); for (uint32_t i = 0; i < n; i++) { Entry e; e.pathId = r.i64(); e.name = r.cstr(); e.data = r.bytes(r.u32()); uint32_t k = r.u32(); for (uint32_t j = 0; j < k; j++) { std::string p = r.cstr(); e.deps.push_back({p, r.i64()}); } shaders.push_back(std::move(e)); }
        uint32_t nc = r.u32(); cabs.clear(); for (uint32_t i = 0; i < nc; i++) { std::string k = r.cstr(); cabs[k] = r.cstr(); }
        haveType = true; return true; } catch (...) { return false; }
}
const ShaderIndex::Entry* ShaderIndex::byPathId(int64_t id) const { for (auto& e : shaders) if (e.pathId == id) return &e; return nullptr; }
const ShaderIndex::Entry* ShaderIndex::byName(const std::string& n) const { for (auto& e : shaders) if (e.name == n) return &e; return nullptr; }

// ------------------------------------------------------------------ one bundle
static bool convertBundle(u::Bundle& b, const ShaderIndex& sh, Result& r, std::vector<std::string>& missing, const Log& log, std::set<std::string>* refs = nullptr) {
    for (auto& node : b.nodes) {
        if (!u::isSerializedNode(node)) continue;
        u::Serialized sf = u::Serialized::parse(node.data); sf.platform = 13;
        // Unity's built-in resources are named with capitals on Android ("Resources/unity_builtin_extra"); PC-built bundles
        // use lower case, which Android does not find, so every material using a built-in shader drew magenta
        for (auto& e : sf.externals) { std::string lo = lower(e.path);
            if (lo == "resources/unity_builtin_extra") e.path = "Resources/unity_builtin_extra"; }
        std::vector<std::string> ext; for (auto& e : sf.externals) ext.push_back(lower(e.path));
        if (refs) for (auto& e : ext) if (e.compare(0, 9, "archive:/") == 0) refs->insert(e.substr(9, e.find('/', 9) - 9));   // archive:/cab-x/cab-x
        int shaderType = -1;
        // read every shader's name with the bundle's own (PC) type before any shader type is swapped for the Android one
        std::map<int64_t, std::string> names; for (auto& o : sf.objects) if (sf.classOf(o) == 48) { try { names[o.pathId] = shaderName(sf.read(o)); } catch (const std::exception& ex) { names[o.pathId] = std::string("?") + ex.what(); } }
        for (auto& o : sf.objects) {
            int cid = sf.classOf(o);
            if (cid == 48) {
                const ShaderIndex::Entry* src = sh.byPathId(o.pathId);
                if (!src) { std::string nm = names[o.pathId]; src = sh.byName(nm); if (!src) { missing.push_back(nm.empty() ? std::to_string(o.pathId) : nm); continue; } }
                u::Reader rr(src->data); u::Val v = u::readVal(sh.type.node, rr);
                if (auto* deps = v.get("m_Dependencies")) for (size_t i = 0; i < deps->items.size() && i < src->deps.size(); i++) { auto& d = deps->items[i]; const std::string& p = src->deps[i].first; if (p.empty()) continue;
                    auto it = std::find(ext.begin(), ext.end(), lower(p)); if (it != ext.end()) d.at("m_FileID").setInt((int64_t)(it - ext.begin() + 1)); else { d.at("m_FileID").setNum(0); d.at("m_PathID").setNum(0); } }
                if (shaderType < 0) { shaderType = o.typeIndex; u::SType t = sh.type; sf.types[shaderType] = t; }
                o.typeIndex = shaderType; u::Writer w(sf.bigEndian); u::writeVal(v, w); o.data = std::move(w.b); r.shaders++;
            } else if (cid == 28) {
                u::Val v = sf.read(o); int fmt = (int)v.at("m_TextureFormat").num(); if (!tex::isPcCompressed(fmt)) continue;
                int w = (int)v.at("m_Width").num(), h = (int)v.at("m_Height").num(); Bytes data = v.at("image data").data;
                if (data.empty()) { auto& sd = v.at("m_StreamData"); std::string p = sd.at("path").s; uint64_t off = (uint64_t)sd.at("offset").num(), size = (uint64_t)sd.at("size").num();
                    std::string leaf = p.substr(p.rfind('/') + 1); u::Node* rn = b.node(leaf); if (!rn || off + size > rn->data.size()) { r.problems.push_back("texture data missing: " + leaf); continue; }
                    data.assign(rn->data.begin() + off, rn->data.begin() + off + size); }
                std::vector<uint8_t> rgba; std::string err; std::string nm; if (auto* n = v.get("m_Name")) nm = n->s;
                if (!tex::toRGBA(fmt, data.data(), data.size(), w, h, rgba, err)) { r.problems.push_back("texture " + nm + ": " + err); continue; }
                v.at("m_TextureFormat").setNum(4); if (auto* m = v.get("m_MipCount")) m->setNum(1); if (auto* m = v.get("m_MipMap")) m->i = 0;
                if (auto* m = v.get("m_CompleteImageSize")) m->setNum((double)rgba.size());
                if (auto* sd = v.get("m_StreamData")) { sd->at("offset").setNum(0); sd->at("size").setNum(0); sd->at("path").s.clear(); }
                v.at("image data").data.assign(rgba.begin(), rgba.end()); sf.write(o, v); r.textures++;
            }
        }
        node.data = sf.save();
    }
    (void)log; return true;
}

// ------------------------------------------------------------------ one mod
bool convertMod(const std::string& mod, const std::string& out, const ShaderIndex& sh, Result& r, const Log& log) {
    makeDirs(out);
    for (const char* t : {"Tables", "TextTables"}) { std::string s = findCI(mod, t); if (!s.empty()) copyTree(s, out + "/" + t); }
    std::string remap = findCI(mod, "FileRemap.json"); std::string bundlesJson = "{\"bundles\":[";
    bool firstB = true; auto addB = [&](const std::string& name, const std::string& hash, size_t size, const std::vector<std::string>& deps = {}, const std::vector<std::string>& gameFiles = {}) {
        std::string d, g; for (auto& x : deps) d += (d.empty() ? "\"" : ",\"") + jsonEsc(x) + "\""; for (auto& x : gameFiles) g += (g.empty() ? "\"" : ",\"") + jsonEsc(x) + "\"";
        bundlesJson += (firstB ? "" : ",") + std::string("{\"name\":\"") + jsonEsc(name) + "\",\"hash\":\"" + hash + "\",\"size\":" + std::to_string(size) + ",\"deps\":[" + d + "],\"depFiles\":[" + g + "]}"; firstB = false; };
    makeDirs(out + "/bundles");
    std::string cfgPath = findCI(mod, "AssetBundleConfig.json"), abDir = findCI(mod, "AssetBundles");
    if (!cfgPath.empty()) {
        std::string s; json::V cfg; if (!readText(cfgPath, s) || !json::parse(s, cfg)) { r.problems.push_back("AssetBundleConfig.json is not valid JSON"); return false; }
        // the mod's own bundles by CAB name (to tell which referenced files are the mod's and which are the game's)
        std::map<std::string, std::string> modCabs;
        auto bundlePath = [&](const std::string& name) { std::string p = abDir; size_t st = 0;
            while (!p.empty() && st <= name.size()) { size_t e = name.find('/', st); std::string part = name.substr(st, e == std::string::npos ? std::string::npos : e - st); p = findCI(p, part); if (e == std::string::npos) break; st = e + 1; }
            return p; };
        for (auto& c : cfg["ListAssetbundleId"].a) { std::string p = bundlePath(c["name"].str()); Bytes raw; if (p.empty() || !readFile(p, raw) || !u::xorKeyFor(raw).empty()) continue;
            try { u::Bundle b = u::Bundle::parse(raw); for (auto& node : b.nodes) if (lower(node.path.substr(0, 4)) == "cab-" && node.path.find('.') == std::string::npos) modCabs[lower(node.path)] = c["name"].str(); } catch (...) {} }
        for (auto& c : cfg["ListAssetbundleId"].a) {
            std::string name = c["name"].str(); std::string p = abDir; size_t st = 0;
            while (!p.empty() && st <= name.size()) { size_t e = name.find('/', st); std::string part = name.substr(st, e == std::string::npos ? std::string::npos : e - st); p = findCI(p, part); if (e == std::string::npos) break; st = e + 1; }
            Bytes raw; if (p.empty() || !readFile(p, raw)) { r.problems.push_back("bundle file missing: " + name); continue; }
            std::vector<std::string> miss;
            try { Bytes key = u::xorKeyFor(raw); if (!key.empty()) { r.problems.push_back("bundle is encrypted: " + name); continue; }
                std::set<std::string> refs; u::Bundle b = u::Bundle::parse(raw); convertBundle(b, sh, r, miss, log, &refs); Bytes outB = b.save();
                std::string hash = u::md5hex("xdmod/" + name); writeFile(out + "/bundles/" + hash, outB); std::vector<std::string> deps, gameFiles; for (auto& x : c["dependencies"].a) deps.push_back(x.str());
                if (deps.empty())   // no dependency list (some mods ship without one): the files the bundle refers to are its dependencies
                    for (auto& cab : refs) { auto m = modCabs.find(cab); if (m != modCabs.end()) { if (m->second != name) deps.push_back(m->second); } else { auto g = sh.cabs.find(cab); if (g != sh.cabs.end()) gameFiles.push_back(g->second); } }
                addB(name, hash, outB.size(), deps, gameFiles); r.bundles++;
                if (log) log(name + ": " + std::to_string(outB.size()) + " bytes"); }
            catch (const std::exception& e) { r.problems.push_back(name + ": " + e.what()); continue; }
            if (!miss.empty()) { std::string m; for (auto& x : miss) m += (m.empty() ? "" : ", ") + x; r.problems.push_back(name + ": no Android version of shader " + m); }
        }
    }
    if (!remap.empty()) {
        std::string s; json::V fv; if (readText(remap, s) && json::parse(s, fv)) {
            writeText(out + "/FileRemap.json", s); makeDirs(out + "/sounds");
            for (auto& n : fv["ListFile"].a) { std::string nf = n["newFile"].str(); if (nf.empty()) continue; std::string src = findCI(findCI(mod, "Files"), nf); Bytes d;
                if (src.empty() || !readFile(src, d)) { r.problems.push_back("sound file missing: " + nf); continue; }
                std::string ln = lower(nf), ext = ".acb"; if (ln.size() > 4 && (ln.substr(ln.size() - 4) == ".acb" || ln.substr(ln.size() - 4) == ".awb")) { ext = ln.substr(ln.size() - 4); ln.resize(ln.size() - 4); }   // newFile may already carry its extension
                std::string name = "criware/android/assets/streamingassets/" + ln + ext, h = u::md5hex(name); writeFile(out + "/sounds/" + h, d); addB(name, h, d.size()); r.sounds++; } }
    }
    for (const char* f : {"AssetRemap.json", "mod.json"}) { std::string p = findCI(mod, f); std::string s; if (!p.empty() && readText(p, s)) writeText(out + "/" + f, s); }
    if (!findCI(mod, "Assets").empty()) copyTree(findCI(mod, "Assets"), out + "/Assets");
    bundlesJson += "]}"; writeText(out + "/bundles.json", bundlesJson);
    // code mods cannot run on Android
    for (auto& e : listDir(mod)) if (lower(e).size() > 4 && lower(e).substr(lower(e).size() - 4) == ".dll") r.problems.push_back("contains C# code (" + e + "): needs an Android port");
    return true;
}

// ------------------------------------------------------------------ sprites (AssetRemap)
static int64_t pid(const std::string& s) { std::string h = u::md5hex(s); int64_t v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | strtol(h.substr(i * 2, 2).c_str(), nullptr, 16); return v ? v : 1; }
bool buildSprites(const std::vector<std::string>& mods, const Stock& stock, const std::string& out, Result& r, const Log& log) {
    makeDirs(out + "/bundles"); std::map<std::string, std::vector<std::pair<std::string, std::string>>> jobs;
    for (auto& m : mods) { std::string p = findCI(m, "AssetRemap.json"), s; json::V v; if (p.empty() || !readText(p, s) || !json::parse(s, v)) continue;
        for (auto& a : v["ListAsset"].a) { if (!a["newBundleName"].str().empty()) { r.problems.push_back("asset redirect to another bundle is not supported yet: " + a["assetName"].str()); continue; }
            jobs[a["bundleName"].str()].push_back({a["assetName"].str(), findCI(findCI(m, "Assets"), a["newAssetName"].str())}); } }
    std::string bj = "{\"bundles\":["; bool first = true;
    for (auto& job : jobs) {
        const std::string& bname = job.first; u::Bundle b; Bytes key; if (!openStock(stock, u::md5hex(bname), b, key)) { r.problems.push_back("game bundle not found: " + bname); continue; }
        u::Node* sn = nullptr; for (auto& n : b.nodes) if (u::isSerializedNode(n)) { sn = &n; break; } if (!sn) continue;
        u::Serialized sf = u::Serialized::parse(sn->data);
        u::SObject *spT = nullptr, *txT = nullptr, *abO = nullptr; for (auto& o : sf.objects) { int c = sf.classOf(o); if (c == 213 && !spT) spT = &o; else if (c == 28 && !txT) txT = &o; else if (c == 142) abO = &o; }
        if (!spT || !txT || !abO) { r.problems.push_back("no sprite template in " + bname); continue; }
        u::SObject spTmpl = *spT, txTmpl = *txT; u::Val ab = sf.read(*abO); u::Val st0 = sf.read(spTmpl), tt0 = sf.read(txTmpl);
        std::string folder; for (auto& c : ab.at("m_Container").items) { std::string k = c.items[0].s; if (k.size() > 4 && k.compare(k.size() - 4, 4, ".png") == 0) { folder = k.substr(0, k.rfind('/')); break; } }
        std::set<std::string> have; for (auto& c : ab.at("m_Container").items) have.insert(c.items[0].s);
        int added = 0; std::vector<u::SObject> extra;
        for (auto& it : job.second) {
            std::string name = it.first, path = folder + "/" + lower(name) + ".png"; if (have.count(path)) continue;
            int w, h, n; uint8_t* px = stbi_load(it.second.c_str(), &w, &h, &n, 4); if (!px) { r.problems.push_back("image unreadable: " + it.second); continue; }
            std::vector<uint8_t> img((size_t)w * h * 4); for (int y = 0; y < h; y++) memcpy(&img[(size_t)y * w * 4], px + (size_t)(h - 1 - y) * w * 4, (size_t)w * 4); stbi_image_free(px);
            int64_t tp = pid(path + "#tex"), sp = pid(path + "#sprite");
            u::Val t = tt0; t.at("m_Name").s = name; t.at("m_Width").setNum(w); t.at("m_Height").setNum(h); t.at("m_TextureFormat").setNum(4); t.at("m_MipCount").setNum(1); t.at("m_CompleteImageSize").setNum((double)img.size());
            t.at("image data").data = img; { auto& sd = t.at("m_StreamData"); sd.at("offset").setNum(0); sd.at("size").setNum(0); sd.at("path").s.clear(); }
            u::Val s = st0; s.at("m_Name").s = name; double pu = s.at("m_PixelsToUnits").f, hw = w / 2.0 / pu, hv = h / 2.0 / pu;
            auto rect = [&](u::Val& rv) { rv.at("x").f = 0; rv.at("y").f = 0; rv.at("width").f = w; rv.at("height").f = h; };
            auto v2 = [](u::Val& vv, double x, double y) { vv.at("x").f = x; vv.at("y").f = y; };
            rect(s.at("m_Rect")); v2(s.at("m_Pivot"), .5, .5); v2(s.at("m_Offset"), 0, 0); { auto& bo = s.at("m_Border"); bo.at("x").f = bo.at("y").f = bo.at("z").f = bo.at("w").f = 0; }
            { std::string gk = u::md5hex(path); auto& rk = s.at("m_RenderDataKey"); auto& g = rk.items[0]; for (int j = 0; j < 4; j++) { uint32_t x = 0; for (int q = 3; q >= 0; q--) x = x << 8 | strtoul(gk.substr((j * 4 + q) * 2, 2).c_str(), nullptr, 16); g.items[j].setInt(x); } rk.items[1].setNum(21300000); }
            s.at("m_AtlasTags").items.clear(); { auto& sa = s.at("m_SpriteAtlas"); sa.at("m_FileID").setNum(0); sa.at("m_PathID").setNum(0); }
            auto& rd = s.at("m_RD"); { auto& tx = rd.at("texture"); tx.at("m_FileID").setNum(0); tx.at("m_PathID").setInt(tp); } rect(rd.at("textureRect")); v2(rd.at("textureRectOffset"), 0, 0); v2(rd.at("atlasRectOffset"), -1, -1);
            { auto& ut = rd.at("uvTransform"); ut.at("x").f = pu; ut.at("y").f = w / 2.0; ut.at("z").f = pu; ut.at("w").f = h / 2.0; } rd.at("downscaleMultiplier").f = 1; rd.at("settingsRaw").setNum(64);
            { float vd[12] = {(float)-hw, (float)hv, 0, (float)hw, (float)-hv, 0, (float)hw, (float)hv, 0, (float)-hw, (float)-hv, 0}; auto& vx = rd.at("m_VertexData"); vx.at("m_VertexCount").setNum(4); auto& ds = vx.at("m_DataSize"); ds.data.assign((uint8_t*)vd, (uint8_t*)vd + 48); ds.data.resize(80, 0); }
            { auto& ib = rd.at("m_IndexBuffer"); if (ib.items.size() != 12) { static const int q[12] = {3, 0, 0, 0, 2, 0, 2, 0, 1, 0, 3, 0}; u::Val proto = ib.items.empty() ? u::makeDefault(ib.node->kids[0].kids[1]) : ib.items[0]; ib.items.assign(12, proto); for (int j = 0; j < 12; j++) ib.items[j].setNum(q[j]); } }
            { auto& sm = rd.at("m_SubMeshes"); if (!sm.items.empty()) { u::Val one = sm.items[0]; one.at("indexCount").setNum(6); one.at("vertexCount").setNum(4); sm.items.assign(1, one); } }
            if (auto* ps = s.get("m_PhysicsShape")) ps->items.clear();
            u::SObject to = txTmpl; to.pathId = tp; sf.write(to, t); u::SObject so = spTmpl; so.pathId = sp; sf.write(so, s); extra.push_back(to); extra.push_back(so);
            auto& pt = ab.at("m_PreloadTable"); int64_t pi = (int64_t)pt.items.size(); u::Val pp = pt.items.empty() ? u::makeDefault(pt.node->kids[0].kids[1]) : pt.items[0];
            for (int64_t id : {tp, sp}) { u::Val q = pp; q.at("m_FileID").setNum(0); q.at("m_PathID").setInt(id); pt.items.push_back(q); }
            auto& cont = ab.at("m_Container"); u::Val ce = cont.items[0]; ce.items[0].s = path; auto& ai = ce.items[1]; ai.at("preloadIndex").setInt(pi); ai.at("preloadSize").setNum(2); ai.at("asset").at("m_FileID").setNum(0); ai.at("asset").at("m_PathID").setInt(sp);
            cont.items.push_back(ce); have.insert(path); added++;
        }
        auto& cont = ab.at("m_Container"); std::stable_sort(cont.items.begin(), cont.items.end(), [](const u::Val& a, const u::Val& b) { return a.items[0].s < b.items[0].s; });
        sf.write(*abO, ab); for (auto& e : extra) sf.objects.push_back(e);
        sn->data = sf.save(); Bytes data = b.save(); std::string stockName = u::md5hex(bname);
        if (g_packs.count(stockName)) { // a downloaded game file: replaced in place (encrypted like the original); the installer keeps a backup
            makeDirs(out + "/replace"); u::xorWith(data, key); writeFile(out + "/replace/" + stockName, data); }
        else { std::string h = u::md5hex("xdsprites/" + bname); writeFile(out + "/bundles/" + h, data);
            bj += (first ? "" : ",") + std::string("{\"name\":\"") + jsonEsc(bname) + "\",\"hash\":\"" + h + "\",\"size\":" + std::to_string(data.size()) + "}"; first = false; }
        if (log) log(bname + ": " + std::to_string(added) + " images added"); r.bundles++;
    }
    bj += "]}"; return writeText(out + "/bundles.json", bj);
}
}  // namespace conv
