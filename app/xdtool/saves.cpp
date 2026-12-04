// Steam (PC) save import: see saves.h.
#include "saves.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
static void setPref(std::string& xml, const std::string& name, const std::string& value) {
    std::string el = "<string name=\"" + urlEncode(name) + "\">" + urlEncode(value) + "</string>"; size_t a, b, vs, ve;
    if (findPref(xml, name, a, b, vs, ve)) { xml.replace(a, b - a, el); return; }
    size_t m = xml.rfind("</map>"); if (m == std::string::npos) { xml = "<?xml version='1.0' encoding='utf-8' standalone='yes' ?>\n<map>\n</map>\n"; m = xml.rfind("</map>"); }
    xml.insert(m, "    " + el + "\n"); }

// ---- PC side
static void walk(const std::string& d, int depth, std::map<std::string, std::string>& hexFiles, std::vector<std::string>& vdfs, std::vector<std::string>& numDirs) {
    if (depth > 5) return;
    for (auto& e : conv::listDir(d)) { std::string p = d + "/" + e;
        if (conv::isDir(p)) { if (e == "backup") continue; bool num = !e.empty() && e.size() <= 10; for (char c : e) if (!isdigit((unsigned char)c)) num = false; if (num) numDirs.push_back(e); walk(p, depth + 1, hexFiles, vdfs, numDirs); continue; }
        std::string lo = e; for (auto& c : lo) c = (char)tolower((unsigned char)c);
        if (lo == "steam_autocloud.vdf") { vdfs.push_back(p); continue; }
        bool hex = e.size() == 32; for (char c : e) if (!isxdigit((unsigned char)c)) hex = false; if (hex && !hexFiles.count(upper(e))) hexFiles[upper(e)] = p; }
}
static std::string toSteamId64(std::string s) {
    std::string d; for (char c : s) if (isdigit((unsigned char)c)) d += c; if (d.empty() || d.size() > 17) return "";
    unsigned long long v = strtoull(d.c_str(), nullptr, 10); if (v < 76561197960265728ULL) v += 76561197960265728ULL; return std::to_string(v); }
Steam readSteam(const std::string& dir, const std::string& userId) {
    Steam s; std::map<std::string, std::string> files; std::vector<std::string> vdfs, nums; walk(dir, 0, files, vdfs, nums); s.files = (int)files.size();
    if (files.empty()) { s.error = "No Steam save files found. Copy the PC save files (32-character names like EA1851C2C704EDBCA7A1BC02DFA279F4) into the saves folder."; return s; }
    std::vector<std::string> ids; if (!userId.empty()) ids.push_back(toSteamId64(userId));
    for (auto& v : vdfs) { std::string t; if (!conv::readText(v, t)) continue; size_t p = t.find("\"accountid\""); if (p == std::string::npos) continue; p = t.find('"', p + 11); if (p == std::string::npos) continue; size_t e = t.find('"', p + 1); if (e != std::string::npos) ids.push_back(toSteamId64(t.substr(p + 1, e - p - 1))); }
    for (auto& n : nums) ids.push_back(toSteamId64(n));
    for (auto& id : ids) { if (id.empty()) continue; if (files.count(slotKey("BRIEF", id))) { s.steamId = id; break; } for (auto* sl : kSlots) if (files.count(slotKey(sl, id))) { s.steamId = id; break; } if (!s.steamId.empty()) break; }
    if (s.steamId.empty()) { s.error = "The Steam account of these saves is not known. Copy steam_autocloud.vdf (in the game's SaveData folder on PC) into the saves folder too, or enter your Steam friend code."; return s; }
    s.matched = true;
    std::string bt; auto bi = files.find(slotKey("BRIEF", s.steamId)); json::V brief;
    if (bi != files.end() && conv::readText(bi->second, bt) && decodeStored(bt, s.briefJson)) json::parse(s.briefJson, brief);
    for (auto* sl : kSlots) { auto f = files.find(slotKey(sl, s.steamId)); if (f == files.end()) continue;
        SlotInfo si; si.slot = sl; si.file = f->second; const json::V& e = brief[f->first.c_str()];
        if (e.t == json::OBJ) { si.listed = true; si.exp = e["PlayerExp"].num(); si.playTime = e["PlayTime"].num(); si.stage = e["MainStageProcess"].num(); si.saveTime = e["SaveTime"].num(); }
        s.slots.push_back(si); }
    if (s.slots.empty()) s.error = "The Steam account was found, but none of its save slots are in the saves folder.";
    return s;
}
std::string steamJson(const Steam& s, bool known) {
    std::string o = "{\"files\":" + std::to_string(s.files) + ",\"matched\":" + (s.matched ? "true" : "false") + ",\"steamId\":" + jstr(s.steamId) + ",\"androidKeys\":" + (known ? "true" : "false") + ",\"error\":" + jstr(s.error) + ",\"slots\":[";
    for (size_t i = 0; i < s.slots.size(); i++) { auto& x = s.slots[i]; char b[256]; snprintf(b, sizeof b, "{\"slot\":\"%s\",\"listed\":%s,\"exp\":%.0f,\"time\":%.0f,\"stage\":%.0f,\"saved\":%.0f}", x.slot.c_str(), x.listed ? "true" : "false", x.exp, x.playTime, x.stage, x.saveTime); o += (i ? "," : "") + std::string(b); }
    return o + "]}";
}

// ---- Android side
int applyToPrefs(const Steam& s, const std::vector<std::string>& slots, const std::map<std::string, std::string>& ak, std::string& xml, const std::function<void(const std::string&)>& log) {
    auto bk = ak.find("BRIEF"); if (bk == ak.end()) { log("the game's slot list name is not known"); return 0; }
    json::V pcBrief; json::parse(s.briefJson, pcBrief);
    json::V brief; std::string cur = prefString(xml, bk->second), curJson; if (!cur.empty() && decodeStored(cur, curJson)) json::parse(curJson, brief); if (brief.t != json::OBJ) { brief = json::V(); brief.t = json::OBJ; }
    int n = 0;
    for (auto& want : slots) {
        const SlotInfo* si = nullptr; for (auto& x : s.slots) if (x.slot == want) si = &x; if (!si) { log(want + ": no Steam save for this slot"); continue; }
        auto key = ak.find(want); if (key == ak.end()) { log(want + ": the game's name for this slot is not known"); continue; }
        if (!si->listed) { log(want + ": not in the Steam slot list, skipped"); continue; }
        std::string data; if (!conv::readText(si->file, data)) { log(want + ": could not read " + si->file); continue; }
        while (!data.empty() && isspace((unsigned char)data.back())) data.pop_back(); size_t a = 0; while (a < data.size() && isspace((unsigned char)data[a])) a++; data = data.substr(a);
        std::string test; if (!decodeStored(data, test)) { log(want + ": the Steam save file is damaged, skipped"); continue; }
        setPref(xml, key->second, data);
        const json::V& e = pcBrief[slotKey(want, s.steamId).c_str()]; bool put = false;
        for (auto& kv : brief.o) if (kv.first == key->second) { kv.second = e; put = true; } if (!put) brief.o.emplace_back(key->second, e);
        log(want + ": copied"); n++; }
    if (n) { std::string j; dump(brief, j, 0); setPref(xml, bk->second, encodeStored(j)); }
    return n;
}
}  // namespace saves
