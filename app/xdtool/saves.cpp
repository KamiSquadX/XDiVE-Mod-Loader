// Steam (PC) save import: see saves.h.
#include "saves.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <thread>
#include "../../loader/json.h"
#include "convert.h"

namespace saves {
const char* const kSlots[6] = {"AUTO_SAVE", "SAVE_DATA_1", "SAVE_DATA_2", "SAVE_DATA_3", "SAVE_DATA_4", "SAVE_DATA_5"};
static std::string upper(std::string s) { for (auto& c : s) c = (char)toupper((unsigned char)c); return s; }
std::string slotKey(const std::string& slot, const std::string& id) { return upper(u::md5hex("LOCAL-" + slot + "-" + id)); }

// ---- text formats
static const char* B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static bool unbase64(const std::string& s, u::Bytes& out) {
    out.clear(); uint32_t acc = 0; int bits = 0;
    for (char c : s) { if (c == '=' ) break; if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue; const char* p = strchr(B64, c); if (!p || !c) return false;
        acc = acc << 6 | (uint32_t)(p - B64); bits += 6; if (bits >= 8) { bits -= 8; out.push_back((uint8_t)(acc >> bits)); } }
    return true; }
static std::string base64(const u::Bytes& b) {
    std::string o; size_t i = 0;
    for (; i + 2 < b.size(); i += 3) { uint32_t v = b[i] << 16 | b[i + 1] << 8 | b[i + 2]; o += B64[v >> 18]; o += B64[v >> 12 & 63]; o += B64[v >> 6 & 63]; o += B64[v & 63]; }
    if (i + 1 == b.size()) { uint32_t v = b[i] << 16; o += B64[v >> 18]; o += B64[v >> 12 & 63]; o += "=="; }
    else if (i + 2 == b.size()) { uint32_t v = b[i] << 16 | b[i + 1] << 8; o += B64[v >> 18]; o += B64[v >> 12 & 63]; o += B64[v >> 6 & 63]; o += '='; }
    return o; }
// a stored string: base64 of [int32 byte count][UTF-16LE text]
static bool decodeStored(const std::string& b64, std::string& text) {
    u::Bytes b; if (!unbase64(b64, b) || b.size() < 4) return false; uint32_t n = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24; if (n > b.size() - 4) return false;
    text.clear(); for (size_t i = 4; i + 1 < 4 + (size_t)n; i += 2) { uint32_t c = b[i] | b[i + 1] << 8;
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < 4 + (size_t)n) { uint32_t l = b[i + 2] | b[i + 3] << 8; c = 0x10000 + ((c - 0xD800) << 10) + (l - 0xDC00); i += 2; }
        json::utf8(text, c); }
    return true; }
static std::string encodeStored(const std::string& text) {
    u::Bytes w(4); auto put = [&](uint32_t c) { w.push_back((uint8_t)c); w.push_back((uint8_t)(c >> 8)); };
    for (size_t i = 0; i < text.size();) { uint8_t c = (uint8_t)text[i]; uint32_t u = c; int n = 0;
        if (c >= 0xF0) { u = c & 7; n = 3; } else if (c >= 0xE0) { u = c & 15; n = 2; } else if (c >= 0xC0) { u = c & 31; n = 1; }
        i++; for (int k = 0; k < n && i < text.size(); k++) u = u << 6 | ((uint8_t)text[i++] & 63);
        if (u >= 0x10000) { u -= 0x10000; put(0xD800 + (u >> 10)); put(0xDC00 + (u & 1023)); } else put(u); }
    uint32_t n = (uint32_t)(w.size() - 4); w[0] = (uint8_t)n; w[1] = (uint8_t)(n >> 8); w[2] = (uint8_t)(n >> 16); w[3] = (uint8_t)(n >> 24);
    return base64(w); }
// the game's JSON style (Json.NET, indented by two spaces)
static std::string jstr(const std::string& s) { std::string o = "\""; for (unsigned char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += (char)c; } else if (c == '\n') o += "\\n"; else if (c == '\r') o += "\\r"; else if (c == '\t') o += "\\t"; else if (c < 0x20) { char b[8]; snprintf(b, 8, "\\u%04x", c); o += b; } else o += (char)c; } return o + "\""; }
static void dump(const json::V& v, std::string& o, int ind) {
    std::string pad(ind * 2, ' '), pad2((ind + 1) * 2, ' ');
    switch (v.t) {
        case json::NUL: o += "null"; break; case json::BOOL: o += v.b ? "true" : "false"; break; case json::STR: o += jstr(v.s); break;
        case json::NUM: { char b[40]; if (v.n == (double)(long long)v.n) snprintf(b, sizeof b, "%lld", (long long)v.n); else snprintf(b, sizeof b, "%.17g", v.n); o += b; break; }
        case json::ARR: if (v.a.empty()) { o += "[]"; break; } o += "[\n"; for (size_t i = 0; i < v.a.size(); i++) { o += pad2; dump(v.a[i], o, ind + 1); o += i + 1 < v.a.size() ? ",\n" : "\n"; } o += pad + "]"; break;
        case json::OBJ: if (v.o.empty()) { o += "{}"; break; } o += "{\n"; for (size_t i = 0; i < v.o.size(); i++) { o += pad2 + jstr(v.o[i].first) + ": "; dump(v.o[i].second, o, ind + 1); o += i + 1 < v.o.size() ? ",\n" : "\n"; } o += pad + "}"; break; }
}
// PlayerPrefs XML (Unity on Android percent-encodes names and values)
static std::string urlDecode(const std::string& s) { std::string o; for (size_t i = 0; i < s.size(); i++) { if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) { o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else o += s[i]; } return o; }
static std::string urlEncode(const std::string& s) { std::string o; for (unsigned char c : s) { if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '*') o += (char)c; else { char b[4]; snprintf(b, 4, "%%%02X", c); o += b; } } return o; }
static bool findPref(const std::string& xml, const std::string& name, size_t& start, size_t& end, size_t& vs, size_t& ve) {
    std::string tag = "<string name=\"" + urlEncode(name) + "\">"; size_t p = xml.find(tag); if (p == std::string::npos) return false;
    size_t e = xml.find("</string>", p); if (e == std::string::npos) return false; start = p; vs = p + tag.size(); ve = e; end = e + 9; return true; }
std::string prefString(const std::string& xml, const std::string& name) { size_t a, b, vs, ve; if (!findPref(xml, name, a, b, vs, ve)) return ""; return urlDecode(xml.substr(vs, ve - vs)); }
std::vector<std::string> prefTexts(const std::string& xml) {
    std::vector<std::string> r;
    for (size_t p = 0; (p = xml.find("<string name=", p)) != std::string::npos;) { size_t vs = xml.find('>', p), ve = vs == std::string::npos ? vs : xml.find("</string>", vs); if (ve == std::string::npos) break; p = ve;
        u::Bytes b; if (!unbase64(urlDecode(xml.substr(vs + 1, ve - vs - 1)), b) || b.size() < 8) continue;
        std::string t; for (size_t i = 0; i + 1 < b.size(); i += 2) if (!b[i + 1] && b[i] >= 0x20 && b[i] < 0x7f) t += (char)b[i];   // UTF-16LE text (the JSON is ASCII)
        if (!t.empty()) r.push_back(t); }
    return r; }
static void setPref(std::string& xml, const std::string& name, const std::string& value) {
    std::string el = "<string name=\"" + urlEncode(name) + "\">" + urlEncode(value) + "</string>"; size_t a, b, vs, ve;
    if (findPref(xml, name, a, b, vs, ve)) { xml.replace(a, b - a, el); return; }
    size_t m = xml.rfind("</map>"); if (m == std::string::npos) { xml = "<?xml version='1.0' encoding='utf-8' standalone='yes' ?>\n<map>\n</map>\n"; m = xml.rfind("</map>"); }
    xml.insert(m, "    " + el + "\n"); }

// ---- PC side
static void walk(const std::string& d, int depth, std::map<std::string, std::string>& hexFiles, std::vector<std::string>& numDirs) {
    if (depth > 5) return;
    for (auto& e : conv::listDir(d)) { std::string p = d + "/" + e;
        if (conv::isDir(p)) { if (e == "backup") continue; bool num = !e.empty() && e.size() <= 10; for (char c : e) if (!isdigit((unsigned char)c)) num = false; if (num) numDirs.push_back(e); walk(p, depth + 1, hexFiles, numDirs); continue; }
        bool hex = e.size() == 32; for (char c : e) if (!isxdigit((unsigned char)c)) hex = false; if (hex && !hexFiles.count(upper(e))) hexFiles[upper(e)] = p; }
}
static std::string toSteamId64(std::string s) {
    std::string d; for (char c : s) if (isdigit((unsigned char)c)) d += c; if (d.empty() || d.size() > 17) return "";
    unsigned long long v = strtoull(d.c_str(), nullptr, 10); if (v < 76561197960265728ULL) v += 76561197960265728ULL; return std::to_string(v); }
// The Steam account from the slot list's own file name, MD5("LOCAL-BRIEF-<SteamID64>"): every account number
// (1 .. 2^32-1) is tried, four at a time per thread, lowest first. Takes seconds for most accounts.
typedef uint32_t v4 __attribute__((vector_size(16)));
static inline v4 rotl(v4 x, int r) { return x << r | x >> (32 - r); }
static std::string findSteamId(const std::string& briefKey) {
    if (briefKey.size() != 32) return "";
    uint32_t want = 0; for (int i = 3; i >= 0; i--) want = want << 8 | (uint32_t)strtoul(briefKey.substr(i * 2, 2).c_str(), nullptr, 16);
    static const uint32_t K[64] = {0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
        0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
        0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
        0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391};
    static const int S[16] = {7,12,17,22, 5,9,14,20, 4,11,16,23, 6,10,15,21};
    const unsigned long long base = 76561197960265728ULL, chunk = 1ULL << 22, last = 0xFFFFFFFFULL;
    std::atomic<unsigned long long> next{1}, found{0}; std::atomic<bool> stop{false};
    auto work = [&] {
        char m[4][64];
        while (!stop) {
            unsigned long long s0 = next.fetch_add(chunk); if (s0 > last) return; unsigned long long n = std::min(chunk, last + 1 - s0) & ~3ULL;
            for (int l = 0; l < 4; l++) { memset(m[l], 0, 64); snprintf(m[l], 64, "LOCAL-BRIEF-%llu", base + s0 + l); m[l][29] = (char)0x80; m[l][56] = 29 * 8; }
            for (unsigned long long i = 0; i < n && !stop; i += 4) {
                v4 w[16]; for (int j = 0; j < 16; j++) { uint32_t t[4]; for (int l = 0; l < 4; l++) memcpy(&t[l], m[l] + j * 4, 4); w[j] = v4{t[0], t[1], t[2], t[3]}; }
                v4 a = v4{} + 0x67452301u, b = v4{} + 0xefcdab89u, c = v4{} + 0x98badcfeu, d = v4{} + 0x10325476u;
#pragma clang loop unroll(full)
                for (int k = 0; k < 64; k++) { v4 f; int g;
                    if (k < 16) { f = (b & c) | (~b & d); g = k; } else if (k < 32) { f = (d & b) | (~d & c); g = (5 * k + 1) & 15; }
                    else if (k < 48) { f = b ^ c ^ d; g = (3 * k + 5) & 15; } else { f = c ^ (b | ~d); g = (7 * k) & 15; }
                    v4 t = d; d = c; c = b; b = b + rotl(a + f + K[k] + w[g], S[(k >> 4) * 4 + (k & 3)]); a = t; }
                a += 0x67452301u;
                for (int l = 0; l < 4; l++) if (a[l] == want) { unsigned long long id = base + s0 + i + l; if (slotKey("BRIEF", std::to_string(id)) == briefKey) { found = id; stop = true; } }
                for (int l = 0; l < 4; l++) { int p = 28; m[l][p] += 4; while (m[l][p] > '9' && p > 12) { m[l][p] -= 10; m[l][--p]++; } }   // next number: +4
            } }
    };
    unsigned nt = std::max(1u, std::min(16u, std::thread::hardware_concurrency())); std::vector<std::thread> th; for (unsigned i = 0; i < nt; i++) th.emplace_back(work); for (auto& t : th) t.join();
    return found ? std::to_string(found.load()) : "";
}
Steam readSteam(const std::string& dir, const std::string& userId) {
    Steam s; std::map<std::string, std::string> files; std::vector<std::string> nums; walk(dir, 0, files, nums); s.files = (int)files.size();
    if (files.empty()) { s.error = "No Steam save files found. Copy the PC save files (32-character names like EA1851C2C704EDBCA7A1BC02DFA279F4) into the saves folder."; return s; }
    std::vector<std::string> ids; if (!userId.empty()) ids.push_back(toSteamId64(userId));
    for (auto& n : nums) ids.push_back(toSteamId64(n));
    for (auto& id : ids) { if (id.empty()) continue; if (files.count(slotKey("BRIEF", id))) { s.steamId = id; break; } for (auto* sl : kSlots) if (files.count(slotKey(sl, id))) { s.steamId = id; break; } if (!s.steamId.empty()) break; }
    // The slot list can be found by its contents (its entries are named after the other save files); its file name
    // gives the Steam account, and with it the slot of every save.
    std::string briefKey; json::V brief;
    if (s.steamId.empty()) {
        for (auto& f : files) { std::string t, j; json::V v; if (!conv::readText(f.second, t) || !decodeStored(t, j) || !json::parse(j, v) || v.t != json::OBJ || v.o.empty()) continue;
            bool names = true; for (auto& kv : v.o) { if (kv.first.size() != 32) names = false; for (char c : kv.first) if (!isxdigit((unsigned char)c)) names = false; }
            if (names) { briefKey = f.first; s.briefJson = j; brief = v; break; } }
        if (briefKey.empty()) { s.error = "The Steam slot list was not found among these files. Copy all the PC save files into the saves folder."; return s; }
        s.steamId = findSteamId(briefKey); }
    if (s.steamId.empty()) {
        // Account not found: the user picks a target slot for each save.
        for (auto& f : files) { if (f.first == briefKey) continue; SlotInfo si; si.key = f.first; si.file = f.second; const json::V& e = brief[f.first.c_str()];
            if (e.t == json::OBJ) { si.listed = true; si.exp = e["PlayerExp"].num(); si.playTime = e["PlayTime"].num(); si.stage = e["MainStageProcess"].num(); si.saveTime = e["SaveTime"].num(); }
            s.slots.push_back(si); }
        std::stable_sort(s.slots.begin(), s.slots.end(), [](const SlotInfo& a, const SlotInfo& b) { return a.saveTime > b.saveTime; });
        if (s.slots.empty()) s.error = "Only the Steam slot list is in the saves folder: copy the other save files too.";
        else s.note = "The loader could not work out which slot each save was in on Steam. Pick a slot for each save below.";
        return s; }
    s.matched = true;
    std::string bt; auto bi = files.find(slotKey("BRIEF", s.steamId)); brief = json::V(); s.briefJson.clear();
    if (bi != files.end() && conv::readText(bi->second, bt) && decodeStored(bt, s.briefJson)) json::parse(s.briefJson, brief);
    for (auto* sl : kSlots) { auto f = files.find(slotKey(sl, s.steamId)); if (f == files.end()) continue;
        SlotInfo si; si.slot = sl; si.key = f->first; si.file = f->second; const json::V& e = brief[f->first.c_str()];
        if (e.t == json::OBJ) { si.listed = true; si.exp = e["PlayerExp"].num(); si.playTime = e["PlayTime"].num(); si.stage = e["MainStageProcess"].num(); si.saveTime = e["SaveTime"].num(); }
        s.slots.push_back(si); }
    if (s.slots.empty()) s.error = "The Steam account was found, but none of its save slots are in the saves folder.";
    return s;
}
std::string steamJson(const Steam& s, bool known) {
    std::string o = "{\"files\":" + std::to_string(s.files) + ",\"matched\":" + (s.matched ? "true" : "false") + ",\"steamId\":" + jstr(s.steamId) + ",\"androidKeys\":" + (known ? "true" : "false") + ",\"error\":" + jstr(s.error) + ",\"note\":" + jstr(s.note) + ",\"slots\":[";
    for (size_t i = 0; i < s.slots.size(); i++) { auto& x = s.slots[i]; char b[256]; snprintf(b, sizeof b, "{\"slot\":\"%s\",\"key\":\"%s\",\"listed\":%s,\"exp\":%.0f,\"time\":%.0f,\"stage\":%.0f,\"saved\":%.0f}", x.slot.c_str(), x.key.c_str(), x.listed ? "true" : "false", x.exp, x.playTime, x.stage, x.saveTime); o += (i ? "," : "") + std::string(b); }
    return o + "]}";
}

// ---- Android side
int applyToPrefs(const Steam& s, const std::vector<std::string>& slots, const std::map<std::string, std::string>& ak, std::string& xml, const std::function<void(const std::string&)>& log) {
    auto bk = ak.find("BRIEF"); if (bk == ak.end()) { log("the game's slot list name is not known"); return 0; }
    json::V pcBrief; json::parse(s.briefJson, pcBrief);
    json::V brief; std::string cur = prefString(xml, bk->second), curJson; if (!cur.empty() && decodeStored(cur, curJson)) json::parse(curJson, brief); if (brief.t != json::OBJ) { brief = json::V(); brief.t = json::OBJ; }
    int n = 0;
    for (auto& choice : slots) {
        size_t gt = choice.find('>'); std::string want = gt == std::string::npos ? choice : choice.substr(gt + 1), src = gt == std::string::npos ? "" : upper(choice.substr(0, gt));
        const SlotInfo* si = nullptr; for (auto& x : s.slots) if (src.empty() ? (!x.slot.empty() && x.slot == want) : x.key == src) si = &x;
        if (!si) { log(want + (src.empty() ? ": no Steam save for this slot" : ": Steam save " + src + " is no longer in the saves folder")); continue; }
        auto key = ak.find(want); if (key == ak.end()) { log(want + ": the game's name for this slot is not known"); continue; }
        if (!si->listed) { log(want + ": not in the Steam slot list, skipped"); continue; }
        std::string data; if (!conv::readText(si->file, data)) { log(want + ": could not read " + si->file); continue; }
        while (!data.empty() && isspace((unsigned char)data.back())) data.pop_back(); size_t a = 0; while (a < data.size() && isspace((unsigned char)data[a])) a++; data = data.substr(a);
        std::string test; if (!decodeStored(data, test)) { log(want + ": the Steam save file is damaged, skipped"); continue; }
        setPref(xml, key->second, data);
        const json::V& e = pcBrief[si->key.c_str()]; bool put = false;
        for (auto& kv : brief.o) if (kv.first == key->second) { kv.second = e; put = true; } if (!put) brief.o.emplace_back(key->second, e);
        log(want + (si->slot.empty() || si->slot == want ? ": copied" : ": copied from Steam " + si->slot)); n++; }
    if (n) { std::string j; dump(brief, j, 0); setPref(xml, bk->second, encodeStored(j)); }
    return n;
}
}  // namespace saves
