#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "unity.h"

namespace conv {
constexpr int kConverterVersion = 5;   // bump when the conversion output changes (a new version reconverts every mod once)
using Log = std::function<void(const std::string&)>;

// Where the game's own bundles are: asset pack folders and the base APK split (stored zip entries).
struct Stock {
    std::vector<std::string> dirs, apks; std::string originals;   // originals: backups of game files this tool replaced (read first)
    bool load(const std::string& md5name, u::Bytes& out) const;   // raw (still XORed) file
    std::vector<std::string> names() const;                        // every stock bundle file name
};

// Unity 6 shaders taken from the game, so PC (Direct3D) shaders can be replaced by Android ones.
struct ShaderIndex {
    struct Entry { int64_t pathId; std::string name; u::Bytes data; std::vector<std::pair<std::string, int64_t>> deps; };
    u::SType type; bool haveType = false; std::vector<Entry> shaders;
    std::map<std::string, std::string> cabs;   // lower-case CAB name -> the game bundle file (hash name) that holds it
    bool build(const Stock& s, const Log& log);
    bool save(const std::string& path) const;
    bool load(const std::string& path);
    const Entry* byPathId(int64_t id) const; const Entry* byName(const std::string& n) const;
};

struct Result { int bundles = 0, shaders = 0, textures = 0, sounds = 0; std::vector<std::string> problems; };
// Converts one Tangerine mod folder into <out>: Tables/, TextTables/, FileRemap.json, bundles.json and the bundle files.
bool convertMod(const std::string& modDir, const std::string& outDir, const ShaderIndex& shaders, Result& r, const Log& log);
// Adds every AssetRemap sprite of the given mods into copies of the game's bundles. Writes files + bundles.json into <out>.
bool buildSprites(const std::vector<std::string>& modDirs, const Stock& stock, const std::string& outDir, Result& r, const Log& log);

// file helpers
bool readFile(const std::string& p, u::Bytes& b);
bool writeFile(const std::string& p, const u::Bytes& b);
bool readText(const std::string& p, std::string& s);
bool writeText(const std::string& p, const std::string& s);
std::vector<std::string> listDir(const std::string& d);
bool isDir(const std::string& p);
bool makeDirs(const std::string& p);
bool copyTree(const std::string& from, const std::string& to);
std::string findCI(const std::string& dir, const std::string& name);  // case-insensitive child lookup
}  // namespace conv
