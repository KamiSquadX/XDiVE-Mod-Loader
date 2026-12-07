// xdtool: the X DiVE Mod Loader's worker. Converts Tangerine (PC) mods for Android and, on the device, installs them.
//   xdtool index   <cache> --stock <dir>... --apk <file>...
//   xdtool convert <mod dir> <out dir> --shaders <cache>
//   xdtool sprites <out dir> --stock <dir>... --apk <file>... --mod <dir>...
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "convert.h"
#ifndef _WIN32
#include "device.h"
#endif
#ifndef _WIN32
#include <fcntl.h>
#include <sched.h>
#include <unistd.h>
// Root apps (Magisk, KernelSU...) often run root inside the requesting app's mount namespace. Since Android 11 that view
// hides every other app's data folder, so the game would not be found. As root, use the system's own view (init's).
static void useGlobalMounts() { if (getuid() != 0) return; int fd = open("/proc/1/ns/mnt", O_RDONLY | O_CLOEXEC); if (fd < 0) return; setns(fd, CLONE_NEWNS); close(fd); }
#endif
#ifndef XD_VERSION
#define XD_VERSION "0.0.2alpha"
#endif

static void say(const std::string& s) { printf("%s\n", s.c_str()); fflush(stdout); }
int main(int argc, char** argv) {
#ifndef _WIN32
    useGlobalMounts();
#endif
    if (argc < 2) { say("xdtool " XD_VERSION); return 1; }
    std::string cmd = argv[1]; std::vector<std::string> pos, stock, apks, mods; std::string shaders;
    for (int i = 2; i < argc; i++) { std::string a = argv[i];
        if (a == "--stock" && i + 1 < argc) stock.push_back(argv[++i]); else if (a == "--apk" && i + 1 < argc) apks.push_back(argv[++i]);
        else if (a == "--mod" && i + 1 < argc) mods.push_back(argv[++i]); else if (a == "--shaders" && i + 1 < argc) shaders = argv[++i]; else pos.push_back(a); }
    try {
        if (cmd == "version") { say(XD_VERSION); return 0; }
        if (cmd == "index" && pos.size() == 1) { conv::Stock s{stock, apks}; conv::ShaderIndex idx; if (!idx.build(s, say)) { say("ERROR no shaders found in the game files"); return 2; } return idx.save(pos[0]) ? 0 : 3; }
        if (cmd == "convert" && pos.size() == 2) { conv::ShaderIndex idx; if (!idx.load(shaders)) { say("ERROR shader index missing: " + shaders); return 2; }
            conv::Result r; bool ok = conv::convertMod(pos[0], pos[1], idx, r, say);
            for (auto& p : r.problems) say("PROBLEM " + p);
            say("RESULT bundles=" + std::to_string(r.bundles) + " shaders=" + std::to_string(r.shaders) + " textures=" + std::to_string(r.textures) + " sounds=" + std::to_string(r.sounds) + " problems=" + std::to_string(r.problems.size()));
            return ok ? 0 : 4; }
        if (cmd == "sprites" && pos.size() == 1) { conv::Stock s{stock, apks}; conv::Result r; bool ok = conv::buildSprites(mods, s, pos[0], r, say);
            for (auto& p : r.problems) say("PROBLEM " + p); say("RESULT bundles=" + std::to_string(r.bundles)); return ok ? 0 : 4; }
#ifndef _WIN32
        if (cmd == "scan") { dev::Options o; for (size_t k = 0; k + 1 < pos.size(); k++) if (pos[k] == "--root") o.root = pos[k + 1]; say(dev::scanJson(o.root)); return 0; }
        if (cmd == "steamsaves") { std::string r, id; for (size_t k = 0; k + 1 < pos.size(); k++) { if (pos[k] == "--root") r = pos[k + 1]; if (pos[k] == "--steam-id") id = pos[k + 1]; } say(dev::steamSavesJson(r, id)); return 0; }
        if (cmd == "volumes") { say(dev::volumesJson()); return 0; }
        if (cmd == "dirs" && pos.size() == 1) { say(dev::dirsJson(pos[0])); return 0; }
        if (cmd == "mkdir" && pos.size() == 1) { return conv::makeDirs(dev::realPath(pos[0])) ? (say("OK"), 0) : (say("ERROR could not create the folder"), 4); }
        if (cmd == "setup" && pos.size() == 1) { return dev::setupRoot(pos[0]) ? (say("OK"), 0) : (say("ERROR could not create the loader folders there"), 4); }
        if (cmd == "move" && pos.size() == 2) { return dev::moveData(pos[0], pos[1], say) ? (say("OK"), 0) : 4; }
        if (cmd == "start") { dev::Options o; std::string modsFile;
            for (size_t k = 0; k < pos.size(); k++) { const std::string& a = pos[k]; auto nx = [&]() { return k + 1 < pos.size() ? pos[++k] : std::string(); };
                if (a == "--root") o.root = nx(); else if (a == "--pkg") o.pkg = nx(); else if (a == "--mods-file") modsFile = nx(); else if (a == "--lib") o.libDir = nx(); else if (a == "--self-lib") o.selfLibDir = nx(); else if (a == "--flag") o.flags.push_back(nx()); else if (a == "--no-launch") o.noLaunch = true; else if (a == "--allow-missing") o.allowMissing = true; else if (a == "--status") o.status = nx();
                else if (a == "--import-saves") { std::string l = nx(); size_t q = 0; while (q <= l.size()) { size_t e = l.find(',', q); if (e == std::string::npos) e = l.size(); if (e > q) o.importSlots.push_back(l.substr(q, e - q)); q = e + 1; } }
                else if (a == "--steam-id") o.steamId = nx(); }
#if defined(__aarch64__)
            o.selfAbi = "arm64";
#else
            o.selfAbi = "x86_64";
#endif
            if (!modsFile.empty()) { std::string t; if (!conv::readText(dev::realPath(modsFile), t)) conv::readText(modsFile, t); size_t p = 0; while (p < t.size()) { size_t e = t.find(10, p); if (e == std::string::npos) e = t.size(); std::string l = t.substr(p, e - p); while (!l.empty() && (l.back() == 13 || l.back() == ' ')) l.pop_back(); if (!l.empty()) o.mods.push_back(l); p = e + 1; } }
            return dev::start(o, say); }
#endif
    } catch (const std::exception& e) { say(std::string("ERROR ") + e.what()); return 9; }
    say("usage: xdtool index|convert|sprites ..."); return 1;
}
