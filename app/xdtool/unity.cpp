#include "unity.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <cstdio>
#include "../third_party/lz4/lz4.h"
extern "C" {
#include "../third_party/lzma/LzmaDec.h"
}

namespace u {
// ------------------------------------------------------------------ common strings
static const std::map<uint32_t, std::string>& common() {
    static std::map<uint32_t, std::string> m = [] { std::map<uint32_t, std::string> r; struct E { uint32_t o; const char* s; };
        static const E t[] = {
#include "commonstrings.inc"
        };
        for (auto& e : t) r[e.o] = e.s; return r; }();
    return m;
}
static const std::map<std::string, uint32_t>& commonRev() { static std::map<std::string, uint32_t> m = [] { std::map<std::string, uint32_t> r; for (auto& kv : common()) r[kv.second] = kv.first; return r; }(); return m; }

// ------------------------------------------------------------------ type tree blobs
TNode parseBlob(Reader& r, int ver) {
    if (ver >= 23) throw Error("serialized file version 23+ is not supported yet");
    int32_t count = r.i32(), sbSize = r.i32(); size_t ns = ver >= 19 ? 32 : 24;
    size_t nodesAt = r.pos; r.need(ns * count + sbSize); const uint8_t* sb = r.p + nodesAt + ns * count;
    auto str = [&](uint32_t v) -> std::string { if (v & 0x80000000u) { auto it = common().find(v & 0x7FFFFFFF); return it != common().end() ? it->second : std::to_string(v & 0x7FFFFFFF); }
        if (v >= (uint32_t)sbSize) throw Error("bad type tree string"); return std::string((const char*)sb + v); };
    std::vector<TNode> flat(count);
    for (int i = 0; i < count; i++) { TNode& n = flat[i]; n.version = r.i16(); n.level = r.u8(); n.typeFlags = r.u8(); n.type = str(r.u32()); n.name = str(r.u32()); n.byteSize = r.i32(); n.index = r.i32(); n.metaFlag = r.i32(); if (ver >= 19) n.refHash = r.u64(); }
    r.pos += sbSize;
    if (!count) throw Error("empty type tree");
    // rebuild the hierarchy from levels
    TNode root = flat[0];
    // build using indices to avoid dangling pointers: recursive construction
    size_t i = 1;
    std::function<void(TNode&)> fill = [&](TNode& parent) {
        while (i < flat.size() && flat[i].level > parent.level) { parent.kids.push_back(flat[i]); i++; fill(parent.kids.back()); }
    };
    fill(root);
    return root;
}
static void flatten(const TNode& n, std::vector<const TNode*>& o) { o.push_back(&n); for (auto& k : n.kids) flatten(k, o); }
void dumpBlob(Writer& w, const TNode& root, int ver) {
    std::vector<const TNode*> all; flatten(root, all); Writer nodes(w.be), strs; std::map<std::string, uint32_t> off;
    auto put = [&](const std::string& s) -> uint32_t { auto it = off.find(s); if (it != off.end()) return it->second; uint32_t o; auto c = commonRev().find(s);
        if (c != commonRev().end() && c->second) o = c->second | 0x80000000u; else { o = (uint32_t)strs.b.size(); strs.cstr(s); } off[s] = o; return o; };
    for (auto* n : all) { nodes.u16((uint16_t)n->version); nodes.u8(n->level); nodes.u8(n->typeFlags); nodes.u32(put(n->type)); nodes.u32(put(n->name)); nodes.u32((uint32_t)n->byteSize); nodes.u32((uint32_t)n->index); nodes.u32((uint32_t)n->metaFlag); if (ver >= 19) nodes.u64(n->refHash); }
    w.u32((uint32_t)all.size()); w.u32((uint32_t)strs.b.size()); w.raw(nodes.b); w.raw(strs.b);
}

// ------------------------------------------------------------------ values
static bool aligned(int32_t f) { return (f & 0x4000) != 0; }
static int prim(const std::string& t) { // 0 none, else size; negative = signed
    static const std::map<std::string, int> m = {{"SInt8", -1}, {"UInt8", 1}, {"char", 1}, {"short", -2}, {"SInt16", -2}, {"unsigned short", 2}, {"UInt16", 2}, {"int", -4}, {"SInt32", -4},
        {"unsigned int", 4}, {"UInt32", 4}, {"Type*", 4}, {"long long", -8}, {"SInt64", -8}, {"unsigned long long", 8}, {"UInt64", 8}, {"FileSize", 8}};
    auto it = m.find(t); return it == m.end() ? 0 : it->second;
}
Val readVal(const TNode& n, Reader& r) {
    Val v; v.node = &n; bool al = aligned(n.metaFlag); int p = prim(n.type);
    if (p) { if (p < 0) { v.k = Val::INT; int k = -p; uint64_t x = r.un(k); v.i = k == 1 ? (int8_t)x : k == 2 ? (int16_t)x : k == 4 ? (int32_t)x : (int64_t)x; } else { v.k = Val::UINT; v.ui = r.un(p); } }
    else if (n.type == "float") { v.k = Val::FLOAT; v.f = r.f32(); }
    else if (n.type == "double") { v.k = Val::FLOAT; v.f = r.f64(); }
    else if (n.type == "bool") { v.k = Val::BOOL; v.i = r.u8(); }
    else if (n.type == "string") { v.k = Val::STR; int32_t len = r.i32(); if (len < 0) throw Error("bad string length"); r.need(len); v.s.assign((const char*)r.p + r.pos, len); r.pos += len; r.align(); }
    else if (n.type == "TypelessData") { v.k = Val::BYTES; int32_t len = r.i32(); if (len < 0) throw Error("bad data length"); v.data = r.bytes(len); }
    else if (!n.kids.empty() && n.kids[0].type == "Array") {
        if (aligned(n.kids[0].metaFlag)) al = true; v.k = Val::ARR; int32_t size = r.i32(); if (size < 0) throw Error("negative array size");
        const TNode& sub = n.kids[0].kids.at(1); v.items.reserve(size);
        for (int32_t i = 0; i < size; i++) v.items.push_back(readVal(sub, r));
    } else { v.k = Val::OBJ; v.items.reserve(n.kids.size()); for (auto& c : n.kids) { if (c.type == "ManagedReferencesRegistry") throw Error("managed references are not supported"); v.items.push_back(readVal(c, r)); } }
    if (al) r.align();
    return v;
}
void writeVal(const Val& v, Writer& w) {
    const TNode& n = *v.node; bool al = aligned(n.metaFlag); int p = prim(n.type);
    if (p) w.un(p < 0 ? (uint64_t)v.i : v.ui, p < 0 ? -p : p);
    else if (n.type == "float") w.f32((float)v.f);
    else if (n.type == "double") w.f64(v.f);
    else if (n.type == "bool") w.u8(v.i ? 1 : 0);
    else if (n.type == "string") { w.u32((uint32_t)v.s.size()); w.raw(v.s.data(), v.s.size()); w.align(); }
    else if (n.type == "TypelessData") { w.u32((uint32_t)v.data.size()); w.raw(v.data); }
    else if (!n.kids.empty() && n.kids[0].type == "Array") { if (aligned(n.kids[0].metaFlag)) al = true; w.u32((uint32_t)v.items.size()); for (auto& it : v.items) writeVal(it, w); }
    else for (auto& it : v.items) writeVal(it, w);
    if (al) w.align();
}
Val makeDefault(const TNode& n) {
    Val v; v.node = &n; int p = prim(n.type);
    if (p) v.k = p < 0 ? Val::INT : Val::UINT; else if (n.type == "float" || n.type == "double") v.k = Val::FLOAT; else if (n.type == "bool") v.k = Val::BOOL;
    else if (n.type == "string") v.k = Val::STR; else if (n.type == "TypelessData") v.k = Val::BYTES; else if (!n.kids.empty() && n.kids[0].type == "Array") v.k = Val::ARR;
    else { v.k = Val::OBJ; for (auto& c : n.kids) v.items.push_back(makeDefault(c)); }
    return v;
}

// ------------------------------------------------------------------ serialized files
static SType readType(Reader& r, uint32_t ver, bool tree, bool ref) {
    SType t; t.classId = r.i32(); if (ver >= 16) t.stripped = r.u8(); if (ver >= 17) t.scriptIndex = r.i16();
    if (ver >= 13) { if ((ref && t.scriptIndex >= 0) || (ver < 16 && t.classId < 0) || (ver >= 16 && t.classId == 114)) t.scriptId = r.bytes(16); t.oldHash = r.bytes(16); }
    if (tree) { if (ver >= 12 || ver == 10) { t.node = parseBlob(r, ver); t.hasNode = true; } else throw Error("old type tree format");
        if (ver >= 21) { if (ref) { t.className = r.cstr(); t.nameSpace = r.cstr(); t.assembly = r.cstr(); } else { int32_t c = r.i32(); for (int i = 0; i < c; i++) t.deps.push_back(r.i32()); } } }
    return t;
}
static void writeType(Writer& w, const SType& t, uint32_t ver, bool tree, bool ref) {
    w.u32((uint32_t)t.classId); if (ver >= 16) w.u8(t.stripped); if (ver >= 17) w.u16((uint16_t)t.scriptIndex);
    if (ver >= 13) { if ((ref && t.scriptIndex >= 0) || (ver < 16 && t.classId < 0) || (ver >= 16 && t.classId == 114)) { Bytes s = t.scriptId; s.resize(16); w.raw(s); } Bytes h = t.oldHash; h.resize(16); w.raw(h); }
    if (tree) { dumpBlob(w, t.node, ver); if (ver >= 21) { if (ref) { w.cstr(t.className); w.cstr(t.nameSpace); w.cstr(t.assembly); } else { w.u32((uint32_t)t.deps.size()); for (auto d : t.deps) w.u32((uint32_t)d); } } }
}
Serialized Serialized::parse(const Bytes& b) {
    Serialized s; Reader r(b, true); uint32_t metaSize = r.u32(); uint64_t fileSize = r.u32(); s.version = r.u32(); uint64_t dataOffset = r.u32();
    if (s.version < 9) throw Error("serialized file too old");
    s.bigEndian = r.u8(); s.reserved = r.bytes(3);
    if (s.version >= 22) { metaSize = r.u32(); fileSize = r.u64(); dataOffset = r.u64(); s.unknown = (int64_t)r.u64(); }
    (void)metaSize; (void)fileSize;
    r.be = s.bigEndian;
    if (s.version >= 7) s.unityVersion = r.cstr(); if (s.version >= 8) s.platform = r.i32(); if (s.version >= 13) s.typeTree = r.u8();
    int32_t tc = r.i32(); for (int i = 0; i < tc; i++) s.types.push_back(readType(r, s.version, s.typeTree, false));
    if (s.version >= 7 && s.version < 14) s.bigId = r.i32();
    int32_t oc = r.i32(); s.objects.reserve(oc);
    for (int i = 0; i < oc; i++) { SObject o; if (s.bigId) o.pathId = r.i64(); else if (s.version < 14) o.pathId = r.i32(); else { r.align(); o.pathId = r.i64(); }
        uint64_t start = s.version >= 22 ? r.u64() : r.u32(); uint32_t size = r.u32(); o.typeIndex = r.i32(); if (s.version < 16) o.classIdOld = r.u16(); if (s.version == 15 || s.version == 16) r.u8(); if (s.version >= 11 && s.version < 17) r.u16();
        start += dataOffset; if (start + size > b.size()) throw Error("object data past end of file"); o.data.assign(b.begin() + start, b.begin() + start + size); s.objects.push_back(std::move(o)); }
    if (s.version >= 11) { int32_t c = r.i32(); for (int i = 0; i < c; i++) { ScriptId id; id.fileIndex = r.i32(); if (s.version < 14) id.id = r.i32(); else { r.align(); id.id = r.i64(); } s.scripts.push_back(id); } }
    int32_t ec = r.i32(); for (int i = 0; i < ec; i++) { External e; if (s.version >= 6) e.tempEmpty = r.cstr(); if (s.version >= 5) { e.guid = r.bytes(16); e.type = r.i32(); } e.path = r.cstr(); s.externals.push_back(e); }
    if (s.version >= 20) { int32_t c = r.i32(); for (int i = 0; i < c; i++) s.refTypes.push_back(readType(r, s.version, s.typeTree, true)); }
    if (s.version >= 5) s.userInfo = r.cstr();
    return s;
}
Bytes Serialized::save() const {
    if (version < 14 && version != 9) {} // versions 9-13 are written like UnityPy; untested
    Writer meta(bigEndian), data(bigEndian);
    if (version >= 7) meta.cstr(unityVersion); if (version >= 8) meta.u32((uint32_t)platform); if (version >= 13) meta.u8(typeTree);
    meta.u32((uint32_t)types.size()); for (auto& t : types) writeType(meta, t, version, typeTree, false);
    if (version >= 7 && version < 14) meta.u32((uint32_t)bigId);
    std::vector<const SObject*> sorted; for (auto& o : objects) sorted.push_back(&o); std::sort(sorted.begin(), sorted.end(), [](auto a, auto b) { return a->pathId < b->pathId; });
    // metadata alignment is relative to the file start: header is 20 (v<22) or 48 bytes, both multiples of 4
    meta.u32((uint32_t)sorted.size());
    for (auto* o : sorted) { if (bigId) meta.u64((uint64_t)o->pathId); else if (version < 14) meta.u32((uint32_t)o->pathId); else { meta.align(); meta.u64((uint64_t)o->pathId); }
        if (version >= 22) meta.u64(data.b.size()); else meta.u32((uint32_t)data.b.size()); meta.u32((uint32_t)o->data.size()); meta.u32((uint32_t)o->typeIndex);
        if (version < 16) meta.u16(o->classIdOld); if (version == 15 || version == 16) meta.u8(0); if (version >= 11 && version < 17) meta.u16(0);
        data.raw(o->data); data.align(8); }
    if (version >= 11) { meta.u32((uint32_t)scripts.size()); for (auto& s : scripts) { meta.u32((uint32_t)s.fileIndex); if (version < 14) meta.u32((uint32_t)s.id); else { meta.align(); meta.u64((uint64_t)s.id); } } }
    meta.u32((uint32_t)externals.size()); for (auto& e : externals) { if (version >= 6) meta.cstr(e.tempEmpty); if (version >= 5) { Bytes g = e.guid; g.resize(16); meta.raw(g); meta.u32((uint32_t)e.type); } meta.cstr(e.path); }
    if (version >= 20) { meta.u32((uint32_t)refTypes.size()); for (auto& t : refTypes) writeType(meta, t, version, typeTree, true); }
    if (version >= 5) meta.cstr(userInfo);
    Writer w(true); size_t header = 16 + (version < 22 ? 4 : 32); size_t dataOffset = header + meta.b.size(); dataOffset += (16 - dataOffset % 16) % 16; size_t fileSize = dataOffset + data.b.size();
    if (version < 22) { w.u32((uint32_t)meta.b.size()); w.u32((uint32_t)fileSize); w.u32(version); w.u32((uint32_t)dataOffset); w.u8(bigEndian); w.raw(reserved.data(), 3); }
    else { w.u32(0); w.u32(0); w.u32(version); w.u32(0); w.u8(bigEndian); w.raw(reserved.data(), 3); w.u32((uint32_t)meta.b.size()); w.u64(fileSize); w.u64(dataOffset); w.u64((uint64_t)unknown); }
    w.raw(meta.b); w.align(16); w.raw(data.b);
    return w.b;
}

// ------------------------------------------------------------------ bundles
static Bytes decompress(const uint8_t* src, size_t n, size_t outSize, int kind) {
    Bytes out(outSize);
    if (kind == 0) { if (n != outSize) throw Error("bad stored block"); memcpy(out.data(), src, n); return out; }
    if (kind == 2 || kind == 3) { int r = LZ4_decompress_safe((const char*)src, (char*)out.data(), (int)n, (int)outSize); if (r != (int)outSize) throw Error("LZ4 data is damaged"); return out; }
    if (kind == 1) { // 5 property bytes, then the raw LZMA stream
        if (n < 5) throw Error("LZMA data too short");
        ISzAlloc al = {[](ISzAllocPtr, size_t s) -> void* { return malloc(s); }, [](ISzAllocPtr, void* a) { free(a); }};
        SizeT dl = outSize, sl = n - 5; ELzmaStatus st; int r = LzmaDecode(out.data(), &dl, src + 5, &sl, src, 5, LZMA_FINISH_ANY, &st, &al);
        if (r != SZ_OK || dl != outSize) throw Error("LZMA data is damaged"); return out; }
    throw Error("unknown bundle compression " + std::to_string(kind));
}
Bundle Bundle::parse(const Bytes& b) {
    Bundle u; Reader r(b, true); u.signature = r.cstr(); if (u.signature != "UnityFS") throw Error("not a UnityFS bundle");
    u.format = r.u32(); u.player = r.cstr(); u.engine = r.cstr(); r.u64(); uint32_t cs = r.u32(), us = r.u32(); u.dataFlags = r.u32();
    int major = atoi(u.engine.c_str()); bool old = u.engine == "0.0.0" ? false : (major < 2020 || (major == 2020 && u.engine.compare(0, 6, "2020.3") == 0 && atoi(u.engine.c_str() + 7) < 34) || (major == 2021 && u.engine.compare(0, 6, "2021.3") < 0) || (major == 2022 && u.engine.compare(0, 6, "2022.1") < 0));
    if (u.format >= 7 || (major == 2019 && u.engine.compare(0, 9, "2019.4.15") >= 0)) { r.align(16); u.blockAlign = true; }
    if (!old && (u.dataFlags & 0x200) == 0 && (u.dataFlags & 0x400)) {}
    if (old && (u.dataFlags & 0x200)) throw Error("encrypted bundle");
    size_t start = r.pos; Bytes info;
    if (u.dataFlags & 0x80) { if (cs > b.size()) throw Error("bad block info"); info = decompress(b.data() + b.size() - cs, cs, us, u.dataFlags & 0x3F); }
    else { r.need(cs); info = decompress(b.data() + r.pos, cs, us, u.dataFlags & 0x3F); r.pos += cs; }
    Reader ir(info, true); ir.pos = 16; int32_t bc = ir.i32(); struct Blk { uint32_t us, cs; uint16_t fl; }; std::vector<Blk> blocks(bc);
    for (auto& k : blocks) { k.us = ir.u32(); k.cs = ir.u32(); k.fl = ir.u16(); }
    int32_t nc = ir.i32(); struct Dir { int64_t off, size; uint32_t flags; std::string path; }; std::vector<Dir> dirs(nc);
    for (auto& d : dirs) { d.off = ir.i64(); d.size = ir.i64(); d.flags = ir.u32(); d.path = ir.cstr(); }
    if (!old && (u.dataFlags & 0x200)) r.align(16);
    (void)start;
    Bytes all; for (auto& k : blocks) { r.need(k.cs); Bytes d = decompress(b.data() + r.pos, k.cs, k.us, k.fl & 0x3F); r.pos += k.cs; all.insert(all.end(), d.begin(), d.end()); }
    for (auto& d : dirs) { if (d.off + d.size > (int64_t)all.size()) throw Error("bundle entry past end"); Node n; n.path = d.path; n.flags = d.flags; n.data.assign(all.begin() + d.off, all.begin() + d.off + d.size); u.nodes.push_back(std::move(n)); }
    return u;
}
Bytes Bundle::save() const {
    Bytes file; for (auto& n : nodes) file.insert(file.end(), n.data.begin(), n.data.end());
    const size_t chunk = 0x20000; Writer data; std::vector<std::pair<uint32_t, uint32_t>> blocks;
    std::vector<char> tmp(LZ4_compressBound((int)chunk));
    for (size_t o = 0; o < file.size() || (o == 0 && file.empty()); o += chunk) { size_t n = std::min(chunk, file.size() - o);
        int c = LZ4_compress_default((const char*)file.data() + o, tmp.data(), (int)n, (int)tmp.size()); if (c <= 0) throw Error("LZ4 compression failed");
        data.raw(tmp.data(), c); blocks.push_back({(uint32_t)n, (uint32_t)c}); if (file.empty()) break; }
    Writer info(true); for (int i = 0; i < 16; i++) info.u8(0); info.u32((uint32_t)blocks.size()); for (auto& k : blocks) { info.u32(k.first); info.u32(k.second); info.u16(2); }
    info.u32((uint32_t)nodes.size()); uint64_t off = 0; for (auto& n : nodes) { info.u64(off); info.u64(n.data.size()); off += n.data.size(); info.u32(n.flags); info.cstr(n.path); }
    std::vector<char> ci(LZ4_compressBound((int)info.b.size())); int cis = LZ4_compress_default((const char*)info.b.data(), ci.data(), (int)info.b.size(), (int)ci.size()); if (cis <= 0) throw Error("LZ4 compression failed");
    uint32_t flags = 0xC2; // block info at the end, directory combined, LZ4
    Writer w(true); w.cstr(signature); w.u32(format); w.cstr(player); w.cstr(engine); size_t sizeAt = w.b.size(); w.u64(0); w.u32((uint32_t)cis); w.u32((uint32_t)info.b.size()); w.u32(flags);
    if (blockAlign) w.align(16);
    w.raw(data.b); w.raw(ci.data(), cis); w.put64(sizeAt, w.b.size());
    return w.b;
}
bool isSerializedNode(const Node& n) { return (n.flags & 4) != 0 && n.path.find(".resS") == std::string::npos && n.path.find(".resource") == std::string::npos; }

// ------------------------------------------------------------------ helpers
Bytes xorKeyFor(const Bytes& raw) {
    if (raw.size() >= 7 && !memcmp(raw.data(), "UnityFS", 7)) return {};
    static const char tails[2][13] = {"0.0.0", "2020.3.41f1"};
    for (auto* tail : tails) { Bytes kp = {'U', 'n', 'i', 't', 'y', 'F', 'S', 0, 0, 0, 0, 8, '5', '.', 'x', '.', 'x', 0}; kp.insert(kp.end(), tail, tail + strlen(tail) + 1);
        if (raw.size() < kp.size()) continue; Bytes ks(kp.size()); for (size_t i = 0; i < kp.size(); i++) ks[i] = raw[i] ^ kp[i];
        for (size_t p = 1; p <= 16; p++) { bool ok = true; for (size_t i = 0; i < ks.size() && ok; i++) ok = ks[i] == ks[i % p]; if (ok) return Bytes(ks.begin(), ks.begin() + p); } }
    return {0xFF};  // unknown: caller treats as unreadable
}
void xorWith(Bytes& b, const Bytes& key) { if (key.empty()) return; size_t k = key.size(); for (size_t i = 0; i < b.size(); i++) b[i] ^= key[i % k]; }

static void md5raw(const uint8_t* in, size_t len, uint8_t out[16]) {
    static const int r[64] = {7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21};
    static uint32_t K[64]; static bool init = false; if (!init) { for (int i = 0; i < 64; i++) K[i] = (uint32_t)(int64_t)std::floor(std::fabs(std::sin((double)(i + 1))) * 4294967296.0); init = true; }
    uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476}; Bytes m(in, in + len); uint64_t bits = len * 8ull; m.push_back(0x80); while (m.size() % 64 != 56) m.push_back(0); for (int i = 0; i < 8; i++) m.push_back((uint8_t)(bits >> (8 * i)));
    for (size_t o = 0; o < m.size(); o += 64) { uint32_t w[16]; for (int i = 0; i < 16; i++) w[i] = m[o + i * 4] | m[o + i * 4 + 1] << 8 | m[o + i * 4 + 2] << 16 | (uint32_t)m[o + i * 4 + 3] << 24; uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        for (int i = 0; i < 64; i++) { uint32_t f; int g; if (i < 16) f = (b & c) | (~b & d), g = i; else if (i < 32) f = (d & b) | (~d & c), g = (5 * i + 1) % 16; else if (i < 48) f = b ^ c ^ d, g = (3 * i + 5) % 16; else f = c ^ (b | ~d), g = (7 * i) % 16;
            uint32_t t = d; d = c; c = b; uint32_t x = a + f + K[i] + w[g]; b += (x << r[i]) | (x >> (32 - r[i])); a = t; }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; }
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) out[i * 4 + j] = (uint8_t)(h[i] >> (8 * j));
}
static std::string hex16(const uint8_t d[16]) { char o[33]; for (int i = 0; i < 16; i++) snprintf(o + i * 2, 3, "%02x", d[i]); return o; }
std::string md5hex(const std::string& s) { uint8_t d[16]; md5raw((const uint8_t*)s.data(), s.size(), d); return hex16(d); }
std::string md5hex(const Bytes& b) { uint8_t d[16]; md5raw(b.data(), b.size(), d); return hex16(d); }
}  // namespace u
