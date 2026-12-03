#pragma once
#include <string>
#include <vector>
#include <utility>
#include <cstdlib>
#include <cstring>
namespace json {
enum T { NUL, BOOL, NUM, STR, ARR, OBJ };
struct V { T t = NUL; bool b = false; double n = 0; std::string s; std::vector<V> a; std::vector<std::pair<std::string, V>> o;
  const V& operator[](const char* k) const { static V z; for (auto& kv : o) if (kv.first == k) return kv.second; return z; }
  std::string str() const { return t == STR ? s : std::string(); }
  double num() const { return t == NUM ? n : t == STR ? strtod(s.c_str(), nullptr) : t == BOOL ? b : 0; } };
inline void utf8(std::string& o, uint32_t u) {
  if (u < 0x80) o += (char)u; else if (u < 0x800) { o += (char)(0xC0 | u >> 6); o += (char)(0x80 | (u & 63)); }
  else if (u < 0x10000) { o += (char)(0xE0 | u >> 12); o += (char)(0x80 | (u >> 6 & 63)); o += (char)(0x80 | (u & 63)); }
  else { o += (char)(0xF0 | u >> 18); o += (char)(0x80 | (u >> 12 & 63)); o += (char)(0x80 | (u >> 6 & 63)); o += (char)(0x80 | (u & 63)); } }
struct P { const char *p, *e; int depth = 0;
  void ws() { while (p < e && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++; }
  bool lit(const char* w) { size_t n = strlen(w); if ((size_t)(e - p) < n || memcmp(p, w, n)) return false; p += n; return true; }
  bool hex(uint32_t& u) { if (e - p < 4) return false; char b[5] = {p[0], p[1], p[2], p[3], 0}; char* q; u = strtoul(b, &q, 16); p += 4; return *q == 0; }
  bool st(std::string& s) { if (p >= e || *p != '"') return false; p++;
    while (p < e && *p != '"') { if (*p != 92) { s += *p++; continue; } if (++p >= e) return false; char c = *p++;
      switch (c) { case 'n': s += '\n'; break; case 't': s += '\t'; break; case 'r': s += '\r'; break; case 'b': s += '\b'; break; case 'f': s += '\f'; break;
        case 'u': { uint32_t u, l; if (!hex(u)) return false; if (u >= 0xD800 && u < 0xDC00 && e - p >= 6 && p[0] == 92 && p[1] == 'u') { p += 2; if (!hex(l)) return false; u = 0x10000 + ((u - 0xD800) << 10) + (l - 0xDC00); } utf8(s, u); break; }
        default: s += c; } }
    if (p >= e) return false; p++; return true; }
  bool val(V& v) { if (++depth > 64) return false; bool r = val2(v); depth--; return r; }
  bool val2(V& v) { ws(); if (p >= e) return false;
    if (*p == '{') { v.t = OBJ; p++; ws(); if (p < e && *p == '}') { p++; return true; }
      for (;;) { ws(); if (p < e && *p == '}') { p++; return true; } std::string k; if (!st(k)) return false; ws(); if (p >= e || *p++ != ':') return false;
        v.o.emplace_back(k, V()); if (!val(v.o.back().second)) return false; ws(); if (p >= e) return false; if (*p == ',') { p++; continue; } if (*p == '}') { p++; return true; } return false; } }
    if (*p == '[') { v.t = ARR; p++; for (;;) { ws(); if (p < e && *p == ']') { p++; return true; } v.a.emplace_back(); if (!val(v.a.back())) return false; ws(); if (p >= e) return false; if (*p == ',') { p++; continue; } if (*p == ']') { p++; return true; } return false; } }
    if (*p == '"') { v.t = STR; return st(v.s); }
    if (lit("true")) { v.t = BOOL; v.b = true; return true; } if (lit("false")) { v.t = BOOL; return true; } if (lit("null")) return true;
    std::string t; while (p < e && strchr("+-.0123456789eE", *p)) t += *p++; if (t.empty()) return false; v.t = NUM; v.n = strtod(t.c_str(), nullptr); return true; } };
inline bool parse(const std::string& s, V& v) { P p{s.data(), s.data() + s.size()}; if (s.compare(0, 3, "\xEF\xBB\xBF") == 0) p.p += 3; return p.val(v); }
}
