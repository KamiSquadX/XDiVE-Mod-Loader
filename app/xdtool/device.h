#pragma once
#include <functional>
#include <string>
#include <vector>
#ifndef XD_TOOL_VERSION
#define XD_TOOL_VERSION "0.0.2alpha"
#endif
namespace dev {
using Out = std::function<void(const std::string&)>;
struct Options {
    std::string root = "/storage/emulated/0/XDiVEModLoader";   // as the player sees it; realPath() maps it for root
    std::string pkg = "jp.co.capcom.rxdoff";
    std::vector<std::string> mods;                       // enabled mod ids (folders under <root>/mods)
    std::vector<std::string> flags;                      // feature switches written for the mod library
    std::string libDir;                                  // where libxdmod.so (ARM64) is
    std::string selfLibDir;                              // where this tool's own-ABI libraries are (libxdboot.so on x86_64)
    std::string selfAbi;
    bool noLaunch = false;
    bool allowMissing = false;                           // start even if the save uses characters/weapons of switched-off mods
    std::string status;                                  // extra copy of the log the loader app can read directly (its private folder)
    std::vector<std::string> importSlots;                // Steam save slots to copy into the game before it starts
    std::string steamId;                                 // SteamID64 found by an earlier read of the saves folder (saves searching for it again)
};
std::string steamSavesJson(const std::string& userRoot, const std::string& steamId);
int start(const Options& o, Out out);
std::vector<std::string> findMods(const std::string& root);
std::string scanJson(const std::string& root);
std::string realPath(std::string p);
std::string volumesJson();
std::string dirsJson(const std::string& path);
bool setupRoot(const std::string& userRoot);
bool moveData(const std::string& fromUser, const std::string& toUser, Out o);
}
