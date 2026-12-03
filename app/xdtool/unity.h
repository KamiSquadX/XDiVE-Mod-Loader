// Minimal Unity asset bundle library for the X DiVE Mod Loader: UnityFS bundles, serialized files (versions 9-22),
// type trees and type-tree driven values. Mirrors UnityPy's file layout so output matches what was tested in game.
#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace u {
using Bytes = std::vector<uint8_t>;
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

struct Reader {
    const uint8_t* p; size_t n, pos = 0; bool be;
    Reader(const uint8_t* d, size_t len, bool bigEndian = false) : p(d), n(len), be(bigEndian) {}
    explicit Reader(const Bytes& b, bool bigEndian = false) : p(b.data()), n(b.size()), be(bigEndian) {}
    void need(size_t k) const { if (pos + k > n) throw Error("read past end of data"); }
    uint64_t un(int k) { need(k); uint64_t v = 0; if (be) for (int i = 0; i < k; i++) v = v << 8 | p[pos + i]; else for (int i = k - 1; i >= 0; i--) v = v << 8 | p[pos + i]; pos += k; return v; }
    uint8_t u8() { return (uint8_t)un(1); } uint16_t u16() { return (uint16_t)un(2); } uint32_t u32() { return (uint32_t)un(4); } uint64_t u64() { return un(8); }
    int16_t i16() { return (int16_t)u16(); } int32_t i32() { return (int32_t)u32(); } int64_t i64() { return (int64_t)u64(); }
    float f32() { uint32_t v = u32(); float f; memcpy(&f, &v, 4); return f; }
    double f64() { uint64_t v = u64(); double f; memcpy(&f, &v, 8); return f; }
    std::string cstr() { size_t e = pos; while (e < n && p[e]) e++; if (e >= n) throw Error("unterminated string"); std::string s((const char*)p + pos, e - pos); pos = e + 1; return s; }
    Bytes bytes(size_t k) { need(k); Bytes b(p + pos, p + pos + k); pos += k; return b; }
    void align(size_t a = 4) { pos = (pos + a - 1) / a * a; }
};
struct Writer {
    Bytes b; bool be;
    explicit Writer(bool bigEndian = false) : be(bigEndian) {}
    void un(uint64_t v, int k) { if (be) for (int i = k - 1; i >= 0; i--) b.push_back((uint8_t)(v >> (8 * i))); else for (int i = 0; i < k; i++) b.push_back((uint8_t)(v >> (8 * i))); }
    void u8(uint8_t v) { un(v, 1); } void u16(uint16_t v) { un(v, 2); } void u32(uint32_t v) { un(v, 4); } void u64(uint64_t v) { un(v, 8); }
    void f32(float f) { uint32_t v; memcpy(&v, &f, 4); u32(v); } void f64(double f) { uint64_t v; memcpy(&v, &f, 8); u64(v); }
    void cstr(const std::string& s) { b.insert(b.end(), s.begin(), s.end()); b.push_back(0); }
    void raw(const void* d, size_t k) { b.insert(b.end(), (const uint8_t*)d, (const uint8_t*)d + k); } void raw(const Bytes& d) { raw(d.data(), d.size()); }
    void align(size_t a = 4) { while (b.size() % a) b.push_back(0); }
    void put32(size_t at, uint32_t v) { Writer w(be); w.u32(v); memcpy(&b[at], w.b.data(), 4); }
    void put64(size_t at, uint64_t v) { Writer w(be); w.u64(v); memcpy(&b[at], w.b.data(), 8); }
};

// ---- type trees
struct TNode {
    int16_t version = 0; uint8_t level = 0, typeFlags = 0; std::string type, name; int32_t byteSize = 0, index = 0, metaFlag = 0; uint64_t refHash = 0;
    std::vector<TNode> kids;
    const TNode* child(const std::string& n) const { for (auto& k : kids) if (k.name == n) return &k; return nullptr; }
};
TNode parseBlob(Reader& r, int ver);
void dumpBlob(Writer& w, const TNode& root, int ver);

// ---- values read through a type tree
struct Val {
    enum K { INT, UINT, FLOAT, BOOL, STR, BYTES, ARR, OBJ } k = OBJ;
    const TNode* node = nullptr; int64_t i = 0; uint64_t ui = 0; double f = 0; std::string s; Bytes data;
    std::vector<Val> items;                                // ARR elements, OBJ fields (in node order)
    Val* get(const std::string& n) { if (k != OBJ || !node) return nullptr; for (size_t j = 0; j < node->kids.size() && j < items.size(); j++) if (node->kids[j].name == n) return &items[j]; return nullptr; }
    Val& at(const std::string& n) { Val* v = get(n); if (!v) throw Error("field missing: " + n); return *v; }
    int64_t num() const { return k == UINT ? (int64_t)ui : k == FLOAT ? (int64_t)f : i; }
    void setNum(double v) { if (k == FLOAT) f = v; else if (k == UINT) ui = (uint64_t)v; else i = (int64_t)v; }
    void setInt(int64_t v) { if (k == FLOAT) f = (double)v; else if (k == UINT) ui = (uint64_t)v; else i = v; }   // exact, for 64-bit ids
};
Val readVal(const TNode& n, Reader& r);
void writeVal(const Val& v, Writer& w);
Val makeDefault(const TNode& n);                           // zero/empty value shaped like the node

// ---- serialized file
struct SType {
    int32_t classId = 0; bool stripped = false; int16_t scriptIndex = -1; Bytes scriptId, oldHash; bool hasNode = false; TNode node;
    std::vector<int32_t> deps; std::string className, nameSpace, assembly;
};
struct SObject { int64_t pathId = 0; int32_t typeIndex = 0; uint16_t classIdOld = 0; Bytes data; };
struct External { std::string tempEmpty; Bytes guid; int32_t type = 0; std::string path; };
struct ScriptId { int32_t fileIndex = 0; int64_t id = 0; };
struct Serialized {
    uint32_t version = 0; bool bigEndian = false; Bytes reserved{0, 0, 0}; int64_t unknown = 0; std::string unityVersion; int32_t platform = 0; bool typeTree = true;
    std::vector<SType> types; int32_t bigId = 0; std::vector<SObject> objects; std::vector<ScriptId> scripts; std::vector<External> externals; std::vector<SType> refTypes; std::string userInfo;
    static Serialized parse(const Bytes& b);
    Bytes save() const;
    int classOf(const SObject& o) const { return version >= 16 ? types.at(o.typeIndex).classId : o.typeIndex; }
    const TNode& nodeOf(const SObject& o) const { return types.at(o.typeIndex).node; }
    Val read(const SObject& o) const { Reader r(o.data, bigEndian); return readVal(nodeOf(o), r); }
    void write(SObject& o, const Val& v) const { Writer w(bigEndian); writeVal(v, w); o.data = std::move(w.b); }
    SObject* find(int64_t pid) { for (auto& o : objects) if (o.pathId == pid) return &o; return nullptr; }
};

// ---- UnityFS bundle
struct Node { std::string path; uint32_t flags = 0; Bytes data; };
struct Bundle {
    std::string signature = "UnityFS"; uint32_t format = 6; std::string player = "5.x.x", engine; uint32_t dataFlags = 0; bool blockAlign = false;
    std::vector<Node> nodes;
    static Bundle parse(const Bytes& b);
    Bytes save() const;                                    // LZ4 blocks, block info at the end (UnityPy "lz4" packer)
    Node* node(const std::string& p) { for (auto& n : nodes) if (n.path == p) return &n; return nullptr; }
};
bool isSerializedNode(const Node& n);

// ---- helpers
Bytes xorKeyFor(const Bytes& raw);                         // the game's repeating XOR key, empty when the file is plain
void xorWith(Bytes& b, const Bytes& key);
std::string md5hex(const std::string& s);
std::string md5hex(const Bytes& b);
}  // namespace u
