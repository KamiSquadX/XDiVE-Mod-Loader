// X DiVE Mod Loader: the Online page (included by main.cpp). Laid out after recomp-ui's netplay screens.
//   Online -> mode page: "LAN / Direct IP" or "X DiVE Online"
//   X DiVE Online: room list from the lobby server, the two channels pinned on top ("CH 1 - Revival X" no mods,
//     "CH 2 - Revival Zero" the three collabs only), then rooms players made (the host's mods, checked on join).
//   LAN / Direct IP: this loader hosts one room on port 8790 (same protocol as the lobby, see
//     MMX DiVE online testing/online/server/lobby.py), or joins one by IP.
// Online mods are separate from the offline mod choices: a room's mods are used for that START only.
// The host's mod picks reset each time unless "Save mods preferences" is ticked.
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>

static const int kLobbyPort = 8790;

// ---------------------------------------------------------------- mod identity shared between players
// Mod folders are named differently on each device, so rooms list mods by key: the collab restorations by
// collab (MHR, DMC, SFV, matching the game core's own checks), everything else by name and version.
static std::string collabOf(const std::string& id) {
    if (id.find("MonHunCollabRestored") != std::string::npos || id.find("MHR_") != std::string::npos) return "MHR";
    if (id.find("DmcCollabRestored") != std::string::npos) return "DMC";
    if (id.find("SFVCollabRestored") != std::string::npos || id.find("SFighter_") != std::string::npos) return "SFV";
    return ""; }
static std::string modKey(const Mod& m) { std::string c = collabOf(m.id); return c.empty() ? m.name + "|" + m.version : c; }
static const char* collabName(const std::string& k) { return k == "MHR" ? "Monster Hunter collab" : k == "DMC" ? "Devil May Cry collab" : k == "SFV" ? "Street Fighter collab" : nullptr; }

// ---------------------------------------------------------------- lobby connection (one at a time)
struct Net {
    int fd = -1, gen = 0; bool connecting = false, connected = false, lan = false, lanHost = false;
    std::string addr, status, err; json::V rooms, room; bool inRoom = false; std::deque<std::string> chat;
    std::string sessionMods, sessionInfo;   // set once the mod check passed: the START list and the online.json for the game
    std::vector<std::string> missing;       // mods this player lacks for the room they tried
} g_net;
static std::mutex g_netTx;
static void netSend(const std::string& o) { std::lock_guard<std::mutex> lk(g_netTx); if (g_net.fd < 0) return; std::string l = o + "\n"; const char* p = l.data(); size_t n = l.size();
    while (n) { ssize_t k = send(g_net.fd, p, n, MSG_NOSIGNAL); if (k <= 0) break; p += k; n -= k; } }
static void netClose() { { std::lock_guard<std::mutex> lk(g_netTx); if (g_net.fd >= 0) { shutdown(g_net.fd, SHUT_RDWR); close(g_net.fd); g_net.fd = -1; } }
    g_net.gen++; g_net.connected = g_net.connecting = false; g_net.inRoom = false; g_net.room = json::V(); g_net.rooms = json::V(); g_net.sessionMods.clear(); g_net.sessionInfo.clear(); }
static void netOn(const json::V& m);
// Finds the X DiVE Online lobby on this network: a broadcast question on UDP 8790, answered by lobby.py. Empty when none
// answers (then 127.0.0.1, which reaches a lobby on this device or, on an emulator, the PC through adb reverse).
static std::string findLobby() {
    int fd = socket(AF_INET, SOCK_DGRAM, 0); if (fd < 0) return std::string(); int one = 1; setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
    timeval tv{0, 400000}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); std::string found;
    for (int round = 0; round < 3 && found.empty(); round++) {
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(kLobbyPort); a.sin_addr.s_addr = INADDR_BROADCAST; const char q[] = "XDIVE_LOBBY?";
        sendto(fd, q, sizeof q - 1, 0, (sockaddr*)&a, sizeof a);
        char b[128]; sockaddr_in from{}; socklen_t fl = sizeof from; ssize_t n = recvfrom(fd, b, sizeof b - 1, 0, (sockaddr*)&from, &fl);
        if (n > 0) { b[n] = 0; if (!strncmp(b, "XDIVE_LOBBY ", 12)) { char ip[64]; inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip); found = std::string(ip) + ":" + (b + 12); } } }
    close(fd); return found; }
static void netConnect(const std::string& given, bool lan, const std::string& name) {
    netClose(); g_net.addr = given; g_net.lan = lan; g_net.connecting = true; g_net.err.clear(); g_net.chat.clear();
    g_net.status = given.empty() ? "Looking for the X DiVE Online server on this network..." : "Connecting to " + given + "...";
    int gen = g_net.gen;
    std::thread([given, name, gen] {
        std::string hostport = given;
        if (hostport.empty()) { hostport = findLobby(); if (hostport.empty()) hostport = "127.0.0.1";
            std::lock_guard<std::mutex> lk(g_mx); if (gen != g_net.gen) return; g_net.addr = hostport; g_net.status = "Connecting to " + hostport + "..."; }
        std::string h = hostport, p = std::to_string(kLobbyPort); size_t c = h.rfind(':'); if (c != std::string::npos) { p = h.substr(c + 1); h = h.substr(0, c); }
        addrinfo hint{}, *ai = nullptr; hint.ai_family = AF_INET; hint.ai_socktype = SOCK_STREAM; int fd = -1;
        if (getaddrinfo(h.c_str(), p.c_str(), &hint, &ai) == 0 && ai) { fd = socket(AF_INET, SOCK_STREAM, 0);
            timeval tv{8, 0}; setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
            if (connect(fd, ai->ai_addr, ai->ai_addrlen) != 0) { close(fd); fd = -1; } freeaddrinfo(ai); }
        { std::lock_guard<std::mutex> lk(g_mx); if (gen != g_net.gen) { if (fd >= 0) close(fd); return; }
          g_net.connecting = false; if (fd < 0) { g_net.err = "Could not reach " + hostport + ". Check the address, and that the host is on the same network or has the port open."; g_net.status.clear(); return; }
          int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one); { std::lock_guard<std::mutex> tk(g_netTx); g_net.fd = fd; } g_net.connected = true; g_net.status = "Connected to " + hostport; }
        netSend("{\"op\":\"hello\",\"name\":" + jsonStr(name) + ",\"ver\":\"" XD_VERSION "\"}"); netSend("{\"op\":\"list\"}");
        std::string buf; char b[4096];
        for (;;) { ssize_t n = recv(fd, b, sizeof b, 0); if (n <= 0) break; buf.append(b, n); size_t e;
            while ((e = buf.find('\n')) != std::string::npos) { std::string line = buf.substr(0, e); buf.erase(0, e + 1); json::V m;
                if (json::parse(line, m)) { std::lock_guard<std::mutex> lk(g_mx); if (gen != g_net.gen) return; netOn(m); } } }
        std::lock_guard<std::mutex> lk(g_mx); if (gen != g_net.gen) return; g_net.connected = false; g_net.inRoom = false; g_net.err = "The connection to " + hostport + " closed.";
        { std::lock_guard<std::mutex> tk(g_netTx); if (g_net.fd == fd) { close(fd); g_net.fd = -1; } } }).detach();
}

// ---------------------------------------------------------------- the room's mod check (g_mx held)
// Works out this player's mods for the room. Fills g_net.missing when something the room needs is not installed.
static bool roomMods(const json::V& r, std::string& list) {
    g_net.missing.clear(); list.clear(); std::string rule = r["rule"].str();
    if (rule == "none") return true;
    for (auto& want : r["mods"].a) { std::string k = want["key"].str(); bool have = false;
        for (auto& m : g_mods) if (modKey(m) == k) { list += m.id + "\n"; have = true; if (collabOf(m.id).empty()) break; }   // a collab is several mods: all of them
        if (!have) g_net.missing.push_back(want["name"].str().empty() ? k : want["name"].str()); }
    return g_net.missing.empty(); }
static void netOn(const json::V& m) {   // g_mx held
    std::string op = m["op"].str();
    if (op == "rooms") g_net.rooms = m["rooms"];
    else if (op == "joined" || op == "room") { g_net.room = m["room"]; g_net.inRoom = true;
        std::string list; if (!roomMods(g_net.room, list)) { netSend("{\"op\":\"leave\"}"); g_net.inRoom = false; g_net.err = "You can't play in " + g_net.room["name"].str() + " yet: it needs mods you don't have."; return; }
        g_net.sessionMods = list;
        g_net.sessionInfo = "{\"mode\":" + std::string(g_net.lan ? "\"lan\"" : "\"online\"") + ",\"server\":" + jsonStr(g_net.addr) + ",\"room\":" + jsonStr(g_net.room["id"].str()) +
            ",\"channel\":" + jsonStr(g_net.room["name"].str()) + ",\"name\":" + jsonStr(g_set.netName) + ",\"host\":" + (g_net.room["host"].str() == g_set.netName ? "true" : "false") + "}"; }
    else if (op == "left") { g_net.inRoom = false; g_net.room = json::V(); netSend("{\"op\":\"list\"}"); }
    else if (op == "chat") { g_net.chat.push_back(m["from"].str() + ": " + m["text"].str()); if (g_net.chat.size() > 50) g_net.chat.pop_front(); }
    else if (op == "error") g_net.err = m["msg"].str();
}

// ---------------------------------------------------------------- LAN / Direct IP host: one room, served by this loader
struct LanHost { int lfd = -1; std::atomic<bool> run{false}; std::string roomJson; } g_lan;
static std::vector<std::string> localIps() { std::vector<std::string> o; ifaddrs* ia = nullptr; if (getifaddrs(&ia) != 0) return o;
    for (ifaddrs* a = ia; a; a = a->ifa_next) if (a->ifa_addr && a->ifa_addr->sa_family == AF_INET && !(a->ifa_flags & IFF_LOOPBACK) && (a->ifa_flags & IFF_UP)) {
        char b[64]; inet_ntop(AF_INET, &((sockaddr_in*)a->ifa_addr)->sin_addr, b, sizeof b); o.push_back(b); }
    freeifaddrs(ia); return o; }
static void lanStop() { g_lan.run = false; if (g_lan.lfd >= 0) { shutdown(g_lan.lfd, SHUT_RDWR); close(g_lan.lfd); g_lan.lfd = -1; } }
static bool lanStart(const std::string& roomName, const std::string& modsJson, int maxPlayers) {
    lanStop(); int fd = socket(AF_INET, SOCK_STREAM, 0); int one = 1; setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(kLobbyPort); a.sin_addr.s_addr = INADDR_ANY;
    if (bind(fd, (sockaddr*)&a, sizeof a) != 0 || listen(fd, 8) != 0) { close(fd); return false; }
    g_lan.lfd = fd; g_lan.run = true;
    std::string base = "\"id\":\"lan\",\"name\":" + jsonStr(roomName) + ",\"pinned\":false,\"rule\":" + (modsJson == "[]" ? "\"none\"" : "\"custom\"") + ",\"mods\":" + modsJson + ",\"max\":" + std::to_string(maxPlayers);
    std::thread([fd, base, maxPlayers] {   // a tiny copy of lobby.py: hello, list, join, leave, chat
        struct C { int fd; std::string name, buf; bool in = false; }; std::vector<C> cs; std::string host;
        auto tx = [](int f, const std::string& s) { std::string l = s + "\n"; send(f, l.data(), l.size(), MSG_NOSIGNAL); };
        auto view = [&]() { std::string p = "["; bool f = true; for (auto& c : cs) if (c.in) { p += (f ? "" : ",") + jsonStr(c.name); f = false; } return "{" + base + ",\"host\":" + jsonStr(host) + ",\"players\":" + p + "]}"; };
        auto pushAll = [&]() { std::string v = "{\"op\":\"room\",\"room\":" + view() + "}"; for (auto& c : cs) if (c.in) tx(c.fd, v); };
        while (g_lan.run) {
            std::vector<pollfd> pf{{fd, POLLIN, 0}}; for (auto& c : cs) pf.push_back({c.fd, POLLIN, 0});
            if (poll(pf.data(), pf.size(), 500) <= 0) continue;
            if (pf[0].revents & POLLIN) { int c = accept(fd, nullptr, nullptr); if (c >= 0) cs.push_back({c}); }
            for (size_t i = 1; i < pf.size(); i++) { if (!(pf[i].revents & (POLLIN | POLLHUP | POLLERR))) continue; C& c = cs[i - 1]; char b[2048]; ssize_t n = recv(c.fd, b, sizeof b, 0);
                if (n <= 0) { close(c.fd); bool was = c.in; c.fd = -1; if (was) { c.in = false; pushAll(); } continue; } c.buf.append(b, n); size_t e;
                while ((e = c.buf.find('\n')) != std::string::npos) { json::V m; std::string line = c.buf.substr(0, e); c.buf.erase(0, e + 1); if (!json::parse(line, m)) continue; std::string op = m["op"].str();
                    if (op == "hello") { c.name = m["name"].str().substr(0, 24); if (c.name.empty()) c.name = "Player"; if (host.empty()) host = c.name; tx(c.fd, "{\"op\":\"welcome\"}"); }
                    else if (op == "list") tx(c.fd, "{\"op\":\"rooms\",\"rooms\":[" + view() + "]}");
                    else if (op == "join" || op == "create") { int in = 0; for (auto& o : cs) in += o.in; if (in >= maxPlayers) tx(c.fd, "{\"op\":\"error\",\"msg\":\"That room is full.\"}"); else { c.in = true; tx(c.fd, "{\"op\":\"joined\",\"room\":" + view() + "}"); pushAll(); } }
                    else if (op == "leave") { c.in = false; tx(c.fd, "{\"op\":\"left\"}"); pushAll(); }
                    else if (op == "chat") { std::string t = "{\"op\":\"chat\",\"from\":" + jsonStr(c.name) + ",\"text\":" + jsonStr(m["text"].str().substr(0, 200)) + "}"; for (auto& o : cs) if (o.in) tx(o.fd, t); } } }
            cs.erase(std::remove_if(cs.begin(), cs.end(), [](const C& c) { return c.fd < 0; }), cs.end()); }
        for (auto& c : cs) close(c.fd); }).detach();
    return true; }

// ---------------------------------------------------------------- host mod picker (separate from the offline choices)
static std::set<std::string> g_hostPick;   // mod keys picked for the room being made
static void hostPickReset() { g_hostPick.clear(); if (g_set.hostModsSave) g_hostPick = g_set.hostMods; }
static void hostPickChanged() { if (g_set.hostModsSave) { g_set.hostMods = g_hostPick; saveSettings(); } }
static std::string hostModsJson() { std::string s = "["; std::set<std::string> done; bool f = true;
    for (auto& m : g_mods) { std::string k = modKey(m); if (!g_hostPick.count(k) || !done.insert(k).second) continue; const char* cn = collabName(k);
        s += (f ? "" : ",") + std::string("{\"key\":") + jsonStr(k) + ",\"name\":" + jsonStr(cn ? cn : m.name) + "}"; f = false; }
    return s + "]"; }
static void hostModPicker(float h) {   // g_mx held
    ImGui::BeginChild("hostmods", ImVec2(0, h), ImGuiChildFlags_Borders); dragScroll();
    std::set<std::string> shown;
    if (g_mods.empty()) ImGui::TextColored(C_MUTED, "No mods installed. The room will be for no mods.");
    for (auto& m : g_mods) { std::string k = modKey(m); if (!shown.insert(k).second) continue; const char* cn = collabName(k);
        bool on = g_hostPick.count(k) > 0; ImGui::PushID(k.c_str());
        if (ImGui::Checkbox(cn ? cn : m.name.c_str(), &on) && tapOk()) { if (on) g_hostPick.insert(k); else g_hostPick.erase(k); hostPickChanged(); }
        ImGui::PopID(); }
    ImGui::EndChild();
    if (ImGui::Checkbox("Save mods preferences", &g_set.hostModsSave)) { if (g_set.hostModsSave) g_set.hostMods = g_hostPick; saveSettings(); }
    ImGui::SameLine(); ImGui::TextColored(C_MUTED, "(the next room you host starts with these mods)"); }

// ---------------------------------------------------------------- the page
enum NetPage { NP_MODE, NP_LIST, NP_LAN, NP_CREATE, NP_ROOM };
static NetPage g_np = NP_MODE; static bool g_npCreateLan = false;
static char g_npName[32], g_npServer[96], g_npIp[64], g_npRoomName[40], g_npChat[200];
static void onlineEnter() {   // from the header's Online button
    snprintf(g_npName, sizeof g_npName, "%s", g_set.netName.c_str()); snprintf(g_npServer, sizeof g_npServer, "%s", g_set.lobbyServer.c_str()); snprintf(g_npIp, sizeof g_npIp, "%s", g_set.lastDirectIp.c_str());
    g_np = g_net.inRoom ? NP_ROOM : g_net.connected ? (g_net.lan ? NP_LAN : NP_LIST) : NP_MODE; }
static void npSaveName() { g_set.netName = g_npName; g_set.lobbyServer = g_npServer; g_set.lastDirectIp = g_npIp; saveSettings(); }
static bool modeCard(const char* id, const char* title, const char* text, float w, float h) {
    ImGui::PushID(id); ImVec2 p = ImGui::GetCursorScreenPos(); bool hit = ImGui::InvisibleButton("card", ImVec2(w, h)) && tapOk(); bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList(); dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(hov ? C_PANEL_H : C_PANEL), px(12)); dl->AddRect(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(hov ? C_GLOW : C_BORDER), px(12), 0, hov ? px(2) : 1);
    dl->AddText(g_big, g_big->FontSize, ImVec2(p.x + px(24), p.y + px(22)), ImGui::GetColorU32(C_ACCENT), title);
    dl->AddText(g_font, g_font->FontSize, ImVec2(p.x + px(24), p.y + px(70)), ImGui::GetColorU32(C_MUTED), text, nullptr, w - px(48));
    ImGui::PopID(); return hit; }
static void roomRow(const json::V& r, bool& join) {
    bool pinned = r["pinned"].b; std::string rule = r["rule"].str(); ImGui::PushID(r["id"].str().c_str());
    ImGui::BeginGroup(); ImGui::PushFont(g_bold); ImGui::TextColored(pinned ? C_GLOW : C_TEXT, "%s%s", pinned ? "[pinned] " : "", r["name"].str().c_str()); ImGui::PopFont();
    std::string mods = rule == "none" ? "No mods" : rule == "collab" ? "Collab mods only (Monster Hunter, Devil May Cry, Street Fighter)" : r["mods"].a.empty() ? "No mods" : "";
    if (mods.empty()) for (auto& x : r["mods"].a) mods += (mods.empty() ? "Mods: " : ", ") + x["name"].str();
    ImGui::TextColored(C_MUTED, "%d / %d players    %s", (int)r["players"].a.size(), (int)r["max"].num(), mods.c_str()); ImGui::EndGroup();
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - px(130)); if (ImGui::Button("Join", ImVec2(px(120), 0)) && tapOk()) join = true;
    ImGui::Separator(); ImGui::PopID(); }
static void onlineView(float w, float h) {
    std::lock_guard<std::mutex> lk(g_mx); float bh = px(46);
    if (g_np == NP_MODE) {
        ImGui::PushFont(g_bold); ImGui::Text("Online"); ImGui::PopFont(); ImGui::TextColored(C_MUTED, "Play X DiVE with other players. Your offline mods are not changed: each room picks its own mods for that START.");
        ImGui::SetNextItemWidth(px(320)); if (ImGui::InputTextWithHint("Your name", "Player name", g_npName, sizeof g_npName)) npSaveName(); ImGui::Spacing();
        float cw = (w - px(20)) / 2, ch = px(190); bool named = g_npName[0] != 0;
        if (!named) ImGui::BeginDisabled();
        if (modeCard("lan", "LAN / Direct IP", "Host a room on this device or join one by IP address. For players on the same network, or with the port forwarded (TCP 8790).", cw, ch)) { g_np = NP_LAN; }
        ImGui::SameLine(); if (modeCard("online", "X DiVE Online", "The room list on the X DiVE Online server. CH 1 - Revival X (no mods) and CH 2 - Revival Zero (collab mods) are always open.", cw, ch)) { npSaveName(); g_np = NP_LIST; netConnect(g_npServer, false, g_npName); }   // empty: found on this network
        if (!named) { ImGui::EndDisabled(); ImGui::TextColored(C_WARN, "Enter your name first."); }
        ImGui::Spacing(); ImGui::SetNextItemWidth(px(420)); if (ImGui::InputTextWithHint("X DiVE Online server", "empty: found on this network", g_npServer, sizeof g_npServer)) npSaveName();
        return; }
    if (g_np == NP_LIST || (g_np == NP_LAN && g_net.connected && !g_net.lanHost && !g_net.inRoom)) {
        ImGui::PushFont(g_bold); ImGui::Text("%s", g_net.lan ? "LAN / Direct IP" : "X DiVE Online"); ImGui::PopFont(); ImGui::SameLine(); ImGui::TextColored(g_net.connected ? C_OK : C_MUTED, "  %s", g_net.status.c_str());
        if (ImGui::Button("< Online", ImVec2(px(150), 0))) { netClose(); g_np = NP_MODE; } ImGui::SameLine(); if (ImGui::Button("Refresh", ImVec2(px(150), 0))) netSend("{\"op\":\"list\"}");
        if (!g_net.lan) { ImGui::SameLine(); if (ImGui::Button("Host a room", ImVec2(px(200), 0)) && g_net.connected) { hostPickReset(); g_npCreateLan = false; snprintf(g_npRoomName, sizeof g_npRoomName, "%s's room", g_npName); g_np = NP_CREATE; } }
        if (!g_net.err.empty()) { ImGui::TextColored(C_BAD, "%s", g_net.err.c_str()); for (auto& m : g_net.missing) ImGui::BulletText("Missing: %s", m.c_str()); }
        ImGui::BeginChild("rooms", ImVec2(0, 0), ImGuiChildFlags_Borders); dragScroll();
        if (g_net.connecting) ImGui::TextColored(C_MUTED, "Connecting...");
        else if (g_net.rooms.a.empty() && g_net.connected) ImGui::TextColored(C_MUTED, "No rooms yet.");
        for (auto& r : g_net.rooms.a) { bool join = false; roomRow(r, join);
            if (join) { std::string l; g_net.err.clear(); if (roomMods(r, l)) netSend("{\"op\":\"join\",\"id\":" + jsonStr(r["id"].str()) + "}"); else g_net.err = "You need these mods for " + r["name"].str() + ":"; } }
        ImGui::EndChild(); if (g_net.inRoom) g_np = NP_ROOM; return; }
    if (g_np == NP_LAN) {
        ImGui::PushFont(g_bold); ImGui::Text("LAN / Direct IP"); ImGui::PopFont();
        if (ImGui::Button("< Online", ImVec2(px(150), 0))) { g_np = NP_MODE; } ImGui::Spacing();
        float cw = (w - px(20)) / 2; ImGui::BeginChild("lanhost", ImVec2(cw, h - px(60)), ImGuiChildFlags_Borders); sectionTitle("H O S T"); ImGui::Spacing();
        ImGui::TextWrapped("Make a room on this device. Players on the same network join with one of these addresses:");
        for (auto& ip : localIps()) ImGui::BulletText("%s", ip.c_str());
        if (primaryButton("Host a LAN room", ImVec2(-1, bh))) { hostPickReset(); g_npCreateLan = true; snprintf(g_npRoomName, sizeof g_npRoomName, "%s's room", g_npName); g_np = NP_CREATE; }
        ImGui::EndChild(); ImGui::SameLine();
        ImGui::BeginChild("lanjoin", ImVec2(0, h - px(60)), ImGuiChildFlags_Borders); sectionTitle("J O I N   D I R E C T"); ImGui::Spacing();
        ImGui::TextWrapped("Type the host's address (shown on their Host panel)."); ImGui::SetNextItemWidth(-1); ImGui::InputTextWithHint("##ip", "192.168.1.20", g_npIp, sizeof g_npIp);
        if (primaryButton(g_net.connecting ? "Connecting..." : "Join Direct", ImVec2(-1, bh), g_npIp[0] && !g_net.connecting)) { npSaveName(); g_net.lanHost = false; netConnect(g_npIp, true, g_npName); }
        if (!g_net.err.empty()) ImGui::TextColored(C_BAD, "%s", g_net.err.c_str());
        ImGui::EndChild(); return; }
    if (g_np == NP_CREATE) {
        ImGui::PushFont(g_bold); ImGui::Text("Host a %s room", g_npCreateLan ? "LAN" : "X DiVE Online"); ImGui::PopFont();
        ImGui::SetNextItemWidth(px(420)); ImGui::InputText("Room name", g_npRoomName, sizeof g_npRoomName);
        ImGui::TextColored(C_MUTED, "Mods for this room (players joining must have them). Your offline mod choices stay as they are.");
        hostModPicker(h - px(230));
        if (ImGui::Button("Cancel", ImVec2(px(160), bh))) g_np = g_npCreateLan ? NP_LAN : NP_LIST; ImGui::SameLine();
        if (primaryButton("Create room", ImVec2(px(240), bh))) { std::string mods = hostModsJson();
            if (g_npCreateLan) { if (lanStart(g_npRoomName, mods, 4)) { g_net.lanHost = true; netConnect("127.0.0.1", true, g_npName); g_np = NP_ROOM; }
                                 else g_net.err = "Could not open port 8790 on this device (is another room already open?)."; }
            else { netSend("{\"op\":\"create\",\"name\":" + jsonStr(g_npRoomName) + ",\"mods\":" + mods + ",\"max\":4}"); g_np = NP_ROOM; } }
        if (!g_net.err.empty()) ImGui::TextColored(C_BAD, "%s", g_net.err.c_str()); return; }
    // NP_ROOM: the waiting room
    { static int joinedGen = -1; if (g_net.lanHost && g_net.connected && !g_net.inRoom && joinedGen != g_net.gen) { joinedGen = g_net.gen; netSend("{\"op\":\"join\",\"id\":\"lan\"}"); } }   // the host joins its own room once connected
    if (!g_net.inRoom && !g_net.lanHost && !g_net.connecting && g_net.room.t != json::OBJ && g_np == NP_ROOM && g_net.connected && !g_net.err.empty()) { g_np = g_net.lan ? NP_LAN : NP_LIST; return; }   // the join was refused
    const json::V& r = g_net.room; std::string rule = r["rule"].str();
    ImGui::PushFont(g_big); ImGui::TextColored(C_GLOW, "%s", g_net.inRoom ? r["name"].str().c_str() : "Joining..."); ImGui::PopFont();
    if (ImGui::Button("Leave room", ImVec2(px(180), 0))) { if (g_net.lanHost) { lanStop(); netClose(); g_net.lanHost = false; g_np = NP_LAN; } else { netSend("{\"op\":\"leave\"}"); g_net.inRoom = false; g_net.room = json::V(); g_np = g_net.lan ? NP_LAN : NP_LIST; if (g_net.lan) netClose(); } return; }
    float cw = w * 0.45f, bodyH = h - px(110);
    ImGui::BeginChild("who", ImVec2(cw, bodyH), ImGuiChildFlags_Borders); sectionTitle("P L A Y E R S"); ImGui::Spacing();
    for (auto& p : r["players"].a) ImGui::BulletText("%s%s", p.str().c_str(), p.str() == r["host"].str() && !r["pinned"].b ? "  (host)" : "");
    ImGui::Spacing(); sectionTitle("M O D S"); ImGui::Spacing();
    if (rule == "none") ImGui::TextWrapped("This room is for no mods. Your mods are switched off when you START from here, and come back when you play offline.");
    else if (rule == "collab") ImGui::TextWrapped("This room is for the three collab mods only (Monster Hunter, Devil May Cry, Street Fighter). They are switched on and everything else off when you START from here.");
    else { for (auto& x : r["mods"].a) ImGui::BulletText("%s", x["name"].str().c_str()); if (r["mods"].a.empty()) ImGui::TextWrapped("No mods."); ImGui::TextColored(C_OK, "You have every mod this room uses."); }
    ImGui::EndChild(); ImGui::SameLine();
    ImGui::BeginChild("chat", ImVec2(0, bodyH), ImGuiChildFlags_Borders); sectionTitle("C H A T"); ImGui::Spacing();
    ImGui::BeginChild("lines", ImVec2(0, bodyH - px(110))); for (auto& c : g_net.chat) ImGui::TextWrapped("%s", c.c_str()); ImGui::SetScrollHereY(1.0f); ImGui::EndChild();
    ImGui::SetNextItemWidth(-px(110)); bool go = ImGui::InputTextWithHint("##say", "Say something", g_npChat, sizeof g_npChat, ImGuiInputTextFlags_EnterReturnsTrue); ImGui::SameLine();
    if ((ImGui::Button("Send", ImVec2(px(100), 0)) || go) && g_npChat[0]) { netSend("{\"op\":\"chat\",\"text\":" + jsonStr(g_npChat) + "}"); g_npChat[0] = 0; }
    ImGui::EndChild();
    ImGui::TextColored(C_MUTED, "Press START to play online in this room. Offline START (outside a room) uses your normal mods.");
}
