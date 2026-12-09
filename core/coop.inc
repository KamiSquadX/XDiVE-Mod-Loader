// Co-op (included by online.inc): the original online game's co-op screens, run by this code because Offline has none of
// their scripts, and wired to the lobby server's co-op rooms (MMX DiVE online testing/online/server/lobby.py).
//   DiVE > Co-op   -> UI_CoopStageSelectUI  the 34 co-op stages (17 areas, 2 parts); Single Player, List of rooms, Create a room
//   List of rooms  -> UI_RoomSelect         the channel's open rooms for the stage; Join, Refresh
//   Create a room  -> UI_CreateRoom         name, open or private
//   a room         -> UI_CoopRoomMain       up to 3 players, Ready, the host's Execute; Battle Preparation sets your loadout
// The online pack ships those prefabs with their own scripts pointed at Offline's OrangeUIBase (see mkonlineui.py), so
// UIManager opens and closes them like any screen; lists are filled here from their templates. When the host starts,
// every member enters the stage through Offline's own pre-battle screen (GoCheckUI). Step 3 adds the other players.
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <atomic>
#include <deque>
#include <thread>

static std::string jq(const std::string& s) { std::string o = "\""; for (unsigned char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += (char)c; } else if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; } else o += (char)c; } return o + "\""; }
static std::string rep(std::string s, const char* tok, const std::string& v) { size_t p = s.find(tok); if (p != std::string::npos) s.replace(p, strlen(tok), v); return s; }

// ---------------------------------------------------------------- lobby connection (the game's own)
static std::mutex g_lobMx; static std::deque<std::string> g_lobIn; static std::vector<std::string> g_lobOut; static int g_lobFd = -1; static std::atomic<int> g_lobState{0};   // 0 off, 1 connecting, 2 up
static void lobSend(const std::string& s) {
    std::lock_guard<std::mutex> lk(g_lobMx); if (g_lobFd < 0) { g_lobOut.push_back(s); return; }   // sent once connected
    std::string l = s + "\n"; const char* p = l.data(); size_t n = l.size();
    while (n) { ssize_t k = send(g_lobFd, p, n, MSG_NOSIGNAL); if (k <= 0) break; p += k; n -= k; } }
static void lobConnect() {
    int was = 0; if (!g_lobState.compare_exchange_strong(was, 1)) return;
    std::string hp = g_onl["server"].str(), name = g_onl["name"].str(), ch = g_onl["room"].str();
    std::thread([hp, name, ch] {
        std::string h = hp, p = "8790"; size_t c = h.rfind(':'); if (c != std::string::npos) { p = h.substr(c + 1); h = h.substr(0, c); }
        addrinfo hint{}, *ai = nullptr; hint.ai_family = AF_INET; hint.ai_socktype = SOCK_STREAM; int fd = -1;
        if (getaddrinfo(h.c_str(), p.c_str(), &hint, &ai) == 0 && ai) { fd = socket(AF_INET, SOCK_STREAM, 0); timeval tv{8, 0}; setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
            if (connect(fd, ai->ai_addr, ai->ai_addrlen) != 0) { close(fd); fd = -1; } freeaddrinfo(ai); }
        if (fd < 0) { L("online: lobby %s unreachable", hp.c_str()); std::lock_guard<std::mutex> lk(g_lobMx); g_lobOut.clear(); g_lobIn.push_back("{\"op\":\"_down\"}"); g_lobState = 0; return; }
        int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
        std::vector<std::string> later; { std::lock_guard<std::mutex> lk(g_lobMx); g_lobFd = fd; later.swap(g_lobOut); } g_lobState = 2; L("online: lobby %s connected", hp.c_str());
        lobSend("{\"op\":\"hello\",\"name\":" + jq(name) + ",\"ver\":\"" XD_VERSION "\",\"game\":true,\"channel\":" + jq(ch) + "}");
        for (auto& s : later) lobSend(s);
        std::string buf; char b[4096];
        for (;;) { ssize_t n = recv(fd, b, sizeof b, 0); if (n <= 0) break; buf.append(b, n); size_t e;
            while ((e = buf.find('\n')) != std::string::npos) { std::lock_guard<std::mutex> lk(g_lobMx); g_lobIn.push_back(buf.substr(0, e)); buf.erase(0, e + 1); } }
        std::lock_guard<std::mutex> lk(g_lobMx); if (g_lobFd == fd) g_lobFd = -1; close(fd); g_lobIn.push_back("{\"op\":\"_down\"}"); g_lobState = 0; L("online: lobby connection closed"); }).detach(); }

// ---------------------------------------------------------------- battle data over UDP (the www netcode)
// In a stage, players send straight to each other over UDP, so a late packet never holds up the ones behind it. The lobby
// tells each player the others' addresses (they say "hi" to it every second) and relays for players who can't reach each
// other directly (e.g. an emulator behind its host's NAT). Events that must arrive stay on the lobby's TCP connection.
#include <arpa/inet.h>
static int g_udpFd = -1; static std::mutex g_udpMx; static std::deque<std::pair<sockaddr_in, std::string>> g_udpIn;
static sockaddr_in g_udpLobby{}; static bool g_udpLobbyOk = false; static int g_lobId = 0; static std::string g_lobKey; static std::vector<std::string> g_lobUdpIps;
static void udpOpen() {
    if (g_udpFd >= 0) return; int fd = socket(AF_INET, SOCK_DGRAM, 0); if (fd < 0) { L("online: no UDP socket"); return; }
    sockaddr_in a{}; a.sin_family = AF_INET; bind(fd, (sockaddr*)&a, sizeof a); int big = 1 << 20; setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &big, sizeof big);
    g_udpFd = fd;
    std::thread([fd] { static char b[65536]; for (;;) { sockaddr_in from{}; socklen_t fl = sizeof from; ssize_t n = recvfrom(fd, b, sizeof b, 0, (sockaddr*)&from, &fl);
        if (n < 0) { if (errno == EINTR) continue; L("online: UDP receive stopped"); break; } if (n == 0) continue;
        std::lock_guard<std::mutex> lk(g_udpMx); if (g_udpIn.size() < 4000) g_udpIn.emplace_back(from, std::string(b, n)); } }).detach(); }
static bool udpAddr(const std::string& ip, int port, sockaddr_in& out) { out = {}; out.sin_family = AF_INET; out.sin_port = htons((uint16_t)port); return inet_pton(AF_INET, ip.c_str(), &out.sin_addr) == 1; }
static void udpSetLobby() {   // after the lobby's welcome: its UDP address (a player who reached it through a tunnel uses its LAN address)
    std::string h = g_onl["server"].str(); int port = 8790; size_t c = h.rfind(':'); if (c != std::string::npos) { port = atoi(h.c_str() + c + 1); h = h.substr(0, c); }
    if ((h == "127.0.0.1" || h == "localhost") && !g_lobUdpIps.empty()) h = g_lobUdpIps[0];
    if (!udpAddr(h, port, g_udpLobby)) { addrinfo hint{}, *ai = nullptr; hint.ai_family = AF_INET; hint.ai_socktype = SOCK_DGRAM;
        if (getaddrinfo(h.c_str(), nullptr, &hint, &ai) == 0 && ai) { g_udpLobby = *(sockaddr_in*)ai->ai_addr; g_udpLobby.sin_port = htons((uint16_t)port); freeaddrinfo(ai); } else { L("online: lobby %s has no UDP address", h.c_str()); return; } }
    g_udpLobbyOk = true; udpOpen(); L("online: battle data over UDP, lobby %s:%d", h.c_str(), port); }
static void udpSend(const sockaddr_in& to, const std::string& s) { if (g_udpFd >= 0) sendto(g_udpFd, s.data(), s.size(), 0, (const sockaddr*)&to, sizeof to); }
static bool sameAddr(const sockaddr_in& a, const sockaddr_in& b) { return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port; }
static void udpHi() { if (g_udpLobbyOk) udpSend(g_udpLobby, "{\"t\":\"hi\",\"id\":" + std::to_string(g_lobId) + ",\"key\":" + jq(g_lobKey) + "}"); }

// ---------------------------------------------------------------- game helpers
static std::string l10n(const char* dictGetter, Obj* key) {   // OrangeGameUtility.GetL10nValue(OrangeTextDataManager.<dict>, key): the player's language
    Obj* td = single("OrangeTextDataManager"); Obj* dict = td ? C(td, dictGetter) : nullptr;
    Obj* s = dict && key ? S("OrangeGameUtility", "GetL10nValue", dict, key) : nullptr; return s ? str(s) : std::string(); }
static std::string loc(const char* key) { std::string r = l10n("get_LOCALIZATION_TABLE_DICT", il2cpp_string_new(key)); return r.empty() ? std::string(key) : r; }
static Obj* stageRow(int id) { Obj* th = single("OrangeTableHelper"); Obj* row = nullptr; if (th) invk(M(K("OrangeTableHelper"), "GetStage", 2), th, "GetStage", id, &row); return row; }
static std::string stageName(Obj* row) { Obj* key = G<Obj*>(row, "w_NAME"); std::string r = l10n("get_STAGETEXT_TABLE_DICT", key); return !r.empty() ? r : key ? str(key) : std::string("?"); }
static int stageStars(int id) {   // stars the player has on the stage (Offline's save)
    Obj* pnm = single("PlayerNetManager"); Obj* dict = pnm ? G<Obj*>(pnm, "dicStage") : nullptr; Obj* info = nullptr; if (!dict) return 0;
    if (!callR<bool>(M(kof(dict), "TryGetValue", 2), dict, "TryGetValue", id, &info) || !info) return 0;
    Obj* nsi = G<Obj*>(info, "netStageInfo"); int8_t star = nsi ? G<int8_t>(nsi, "Star") : 0; Obj* sh = single("StageHelper");
    return sh ? C<int>(sh, "GetStarAmount", (int)star) : 0; }
static Obj* sprite(const char* bundle, const std::string& asset) {
    static const Method* g = gen(M(K("AssetsBundleManager"), "GetAssstSync", 2), {"UnityEngine.Sprite"}); Obj* abm = single("AssetsBundleManager");
    return g && abm ? invk(g, abm, "GetAssstSync<Sprite>", bundle, asset.c_str()) : nullptr; }
static Klass* kText() { return clsNs("UnityEngine.UI", "Text"); }
static Klass* kImage() { return clsNs("UnityEngine.UI", "Image"); }
static void noLoc(Obj* t) { if (void* f = t ? ffind(kof(t), "IsLocalizationText") : nullptr) { bool no = false; il2cpp_field_set_value(t, f, &no); } }
static void stext(Obj* root, const char* path, const std::string& s) { Obj* t = getComp(goFind(root, path), kText()); if (!t) { L("online: no text %s", path); return; } noLoc(t); setText(t, s); }
static void simg(Obj* root, const char* path, Obj* spr) { Obj* i = getComp(goFind(root, path), kImage()); if (i && spr) C(i, "set_sprite", spr); }
static Obj* uiTr(Obj* ui) { return call0(ui, "get_transform"); }
static int iid(Obj* o) { return o ? C<int>(o, "GetInstanceID") : 0; }
static Obj* cloneUnder(Obj* tmplGo, Obj* parentTr, const std::string& name) {
    static const Method* in = M(K("UnityEngine.Object"), "Instantiate", 2, "Object,Transform"); if (!tmplGo || !parentTr) return nullptr;
    Obj* go = invk(in, nullptr, "Instantiate", tmplGo, parentTr); if (!go) return nullptr; setName(go, name); setActive(go, true);
    Obj* tr = call0(go, "get_transform"); V3 one{1, 1, 1}; C(tr, "set_localScale", one); return go; }
static void clearClones(Obj* parentTr) {   // our earlier clones under parentTr
    if (!parentTr) return; std::vector<Obj*> gone; int n = ival(call0(parentTr, "get_childCount"));
    for (int i = 0; i < n; i++) { Obj* c = C(parentTr, "GetChild", i); Obj* go = c ? call0(c, "get_gameObject") : nullptr; if (go && objName(go).compare(0, 4, "XDCo") == 0) gone.push_back(go); }
    for (Obj* go : gone) { setActive(go, false); setName(go, "dead"); SH("UnityEngine.Object", "Destroy", "Object", go); } }
static void setSize(Obj* go, float w, float h) {
    Obj* tr = call0(go, "get_transform"); V2 s{w, h}; C(tr, "set_sizeDelta", s);
    if (Obj* le = getComp(go, clsNs("UnityEngine.UI", "LayoutElement"))) { C(le, "set_preferredWidth", w); C(le, "set_preferredHeight", h); } }

static Obj* tableRow(const char* dictGetter, int id) {   // OrangeDataManager.<dict>[id]
    Obj* dm = single("OrangeDataManager"); Obj* d = dm ? C(dm, dictGetter) : nullptr; Obj* row = nullptr; if (!d) return nullptr;
    return callR<bool>(M(kof(d), "TryGetValue", 2), d, "TryGetValue", id, &row) ? row : nullptr; }
static void rewardsInto(Obj* tmplGo, Obj* parentTr, int group) {   // a stage's reward group as item icons (as the original SetRewardList)
    clearClones(parentTr); Obj* edh = single("ExtendDataHelper"); Obj* gm = single("OrangeGameManager"); if (!edh || !gm || !tmplGo || group <= 0) return;
    Obj* list = C(edh, "GetListGachaByGroup", group); int n = list ? count(list) : 0; Klass* ik = cls("ItemIconBase"); Klass* wk = cls("ItemIconWithAmount");
    const Method* path = M(K("OrangeGameManager"), "GetRewardSpritePath", 4, "NetRewardInfo");
    for (int i = 0; i < n && i < 20; i++) { Obj* g = C(list, "get_Item", i); if (!g) continue;
        Obj* nri = il2cpp_object_new(cls("NetRewardInfo")); C(nri, ".ctor"); int amount = G<int>(g, "n_AMOUNT_MAX");
        P<int8_t>(nri, "RewardType", (int8_t)G<int>(g, "n_REWARD_TYPE")); P<int>(nri, "RewardID", G<int>(g, "n_REWARD_ID")); P<int>(nri, "Amount", amount);
        Obj* b = nullptr; Obj* a = nullptr; int rare = 0; invk(path, gm, "GetRewardSpritePath", nri, &b, &a, &rare);
        Obj* go = cloneUnder(tmplGo, parentTr, "XDCoRew_" + std::to_string(i)); Obj* icon = getComp(go, ik); if (!icon || !b || !a) continue;
        invk(M(kof(icon), "Setup", 5), icon, "IconBase.Setup", i, b, a, nullptr, true); C(icon, "SetRare", rare);
        if (getComp(go, wk)) { if (amount > 1) C(icon, "SetAmount", amount); else C(icon, "ClearAmount"); } } }
static void standLoaded(Obj* parentTr, Obj* prefab, const Method*) {   // a player's standing picture, into the card's stParent
    if (!prefab || !alive(parentTr)) return; static const Method* in = M(K("UnityEngine.Object"), "Instantiate", 2, "Object,Transform");
    int n = ival(call0(parentTr, "get_childCount")); for (int i = 0; i < n; i++) if (Obj* c = C(parentTr, "GetChild", i)) SH("UnityEngine.Object", "Destroy", "Object", call0(c, "get_gameObject"));
    invk(in, nullptr, "Instantiate", prefab, parentTr); }
static void standInto(Obj* parentTr, const std::string& st) {
    if (!parentTr || st.empty()) return; static const Method* g = gen(M(K("AssetsBundleManager"), "GetAssetAndAsyncLoad", 4), {"UnityEngine.GameObject"}); Obj* abm = single("AssetsBundleManager");
    Obj* cb = g && abm ? mkdel(paramClass(g, 2), parentTr, (void*)standLoaded) : nullptr; if (!cb) return;
    invk(g, abm, "GetAssetAndAsyncLoad<GameObject>", ("texture/2d/stand/" + st).c_str(), st.c_str(), cb, 0); }
static void weaponIcon(Obj* icon, int id, int star, int exp, int type) {   // CommonIconBase: the weapon's icon, stars and Main/Sub tag
    Obj* row = id > 0 ? tableRow("get_WEAPON_TABLE_DICT", id) : nullptr; Obj* abso = SG<Obj*>("AssetBundleScriptableObject", "Instance");
    setActive(call0(icon, "get_gameObject"), row != nullptr); if (!row || !abso) return;
    invk(M(kof(icon), "Setup", 5), icon, "CommonIconBase.Setup", 0, G<Obj*>(abso, "m_iconWeapon"), G<Obj*>(row, "s_ICON"), nullptr, true);
    Obj* nwi = il2cpp_object_new(cls("NetWeaponInfo")); C(nwi, ".ctor"); P<int>(nwi, "WeaponID", id); P<uint8_t>(nwi, "Star", (uint8_t)star); P<int>(nwi, "Exp", exp);
    invk(M(kof(icon), "SetOtherInfo", 8, "NetWeaponInfo"), icon, "SetOtherInfo", nwi, type, true, -1, false, false, false, false);
    setActive(goFind(icon, "imgBackupWeapon"), false); setActive(goFind(icon, "imgPlaying"), false);   // the card's own tags: Main / Sub
    setActive(goFind(icon, "imgMainWeapon"), type == 1); setActive(goFind(icon, "imgSubWeapon"), type == 2); }

// the co-op screens' labels (their source text) and the game's key for each: shown in the player's language
static const char* g_coopLabels[][2] = {
    {"後備中", "BACKUP_SETTING"}, {"戰鬥配置", "BATTLE_PREPARE"}, {"取消", "COMMON_CANCEL"}, {"主武器", "COMMON_MAIN_WEAPON"}, {"確定", "COMMON_OK"}, {"副武器", "COMMON_SUB_WEAPON"},
    {"額外獎勵", "CORP_EXTRA_REWARD"}, {"通關領取獎勵", "CORP_GET_REWARD"}, {"本日獎勵次數", "CORP_REWARD_COUNT"}, {"關卡選擇", "CORP_STAGE_SELECT"}, {"類型選擇", "CORP_TYPE_SELECT"},
    {"戰力", "CURRENT_BP"}, {"沒有符合的結果", "EMPTY_RESULT"}, {"額外獲得", "EXTRA_GET"}, {"邀請", "FRIENDLIST_STATUS_INVITE"}, {"更換", "FUNCTION_CHANGE"}, {"創建房間", "FUNCTION_CREATE_ROOM"},
    {"加入", "FUNCTION_JOIN"}, {"快速加入", "FUNCTION_QUICK_JOIN"}, {"刷新", "FUNCTION_REFRESH"}, {"房間列表", "FUNCTION_ROOM_LIST"}, {"出戰", "FUNCTION_STARTER"}, {"出戰中", "FUNCTION_STARTERING"},
    {"掃蕩", "FUNTION_SWEEP"}, {"建議戰力 :", "GUIDE_SUGGEST"}, {"邀請玩家", "INVITE_PLAYER"}, {"等級需求：", "RANK_REQUIRE"}, {"建議戰力", "RECOMMAND_BP"}, {"需求等級", "REQUIRE_LV"},
    {"私人房間", "ROOM_PRIVATE"}, {"開放房間", "ROOM_PUBLIC"}, {"挑戰模式", "SPEEDRUN_CHALLENGE"}, {"通關條件", "STAGE_CLEAR_CONDITION"}, {"關卡情報", "STAGE_INFO"}, {"在線", "STATUS_ONLINE"},
    {"總戰力", "TOTAL_BP"}, {"戰利品", "UI_REWARD"}, {"準備完成", "UI_ROOM_SELECT_READY"}, {"可解鎖", "UI_UNLOCK"}, {"已使用", "UI_USED"}};
static void translateCoop(Obj* ui) {
    int n = 0; for (Obj* t : compsUnder(call0(ui, "get_gameObject"), kText())) { std::string s = str(call0(t, "get_text"));
        for (auto& l : g_coopLabels) if (s == l[0]) { noLoc(t); setText(t, loc(l[1])); n++; break; } }
    L("online: %d co-op labels set", n); }

// ---------------------------------------------------------------- state
struct CoopState {
    Ref sel, rsel, create, room;   // the open screens (OrangeUIBase on each prefab's root)
    std::vector<int> ids; int stage = 0, pickStage = 0; bool pub = true;
    json::V croom, rooms; bool inRoom = false, ready = false, started = false; std::string pendingOpen;
    int goStage = 0, goMode = 0, goFrames = 0; Ref goUi; int roomRewards = 0;   // GoCheckUI: mode 0 solo, 1 enter the room's stage, 2 Battle Preparation only
} g_co;
static bool live(const Ref& r) { return r.o && alive(r.o); }
static const int kCoopMax = 3, kCoopRewards = 2;   // 3 players (the room screen fits three cards); CONST CORP_REWARD_COUNT = 2
static std::vector<int> coopStageIds() { std::vector<int> r; for (int a = 1; a <= 17; a++) for (int p = 1; p <= 2; p++) { int id = 200000 + a * 10 + p; if (stageRow(id)) r.push_back(id); } return r; }
static bool amHost() { return g_co.croom["host"].str() == g_onl["name"].str(); }
static std::string sealOf(int ch, int mw, int sw) {   // this player's battle loadout as JSON (Offline's own builder, as the online game sealed it for the room)
    Obj* pnm = single("PlayerNetManager"); const Method* g = M(K("PlayerNetManager"), "GetNetSealBattleSettingInfo", 5); if (!pnm || !g) return std::string();
    Obj* ids = il2cpp_object_new(paramClass(g, 0)); C(ids, ".ctor"); C(ids, "Add", ch);
    Obj* info = invk(g, pnm, "GetNetSealBattleSettingInfo", ids, nullptr, mw, sw, false); Obj* js = info ? S("JsonHelper", "Serialize", info) : nullptr;
    std::string r = js ? str(js) : std::string(); L("online: loadout for the room, %d chars", (int)r.size()); return r; }
static void coopInfo() {   // this player's card for the room
    Obj* ph = single("PlayerHelper"); Obj* pnm = single("PlayerNetManager"); Obj* pi = pnm ? G<Obj*>(pnm, "playerInfo") : nullptr; Obj* np = pi ? G<Obj*>(pi, "netPlayerInfo") : nullptr;
    int lv = ph ? C<int>(ph, "GetLV") : 1, bp = ph ? C<int>(ph, "GetBattlePower") : 0, ch = np ? G<int>(np, "StandbyChara") : 0, mw = np ? G<int>(np, "MainWeaponID") : 0, sw = np ? G<int>(np, "SubWeaponID") : 0;
    std::string st; Obj* dc = pnm ? G<Obj*>(pnm, "dicCharacter") : nullptr; Obj* ci = nullptr; int skin = 0;
    if (dc && callR<bool>(M(kof(dc), "TryGetValue", 2), dc, "TryGetValue", ch, &ci) && ci) { Obj* ni = G<Obj*>(ci, "netInfo"); skin = ni ? G<int>(ni, "Skin") : 0; }
    Obj* icon = skin > 0 ? (tableRow("get_SKIN_TABLE_DICT", skin) ? G<Obj*>(tableRow("get_SKIN_TABLE_DICT", skin), "s_ICON") : nullptr) : nullptr;
    if (!icon) { Obj* cr = tableRow("get_CHARACTER_TABLE_DICT", ch); icon = cr ? G<Obj*>(cr, "s_ICON") : nullptr; } if (icon) st = "st_" + str(icon);
    auto wnet = [&](int id) -> Obj* { Obj* dw = pnm ? G<Obj*>(pnm, "dicWeapon") : nullptr; Obj* wi = nullptr; if (!dw || id <= 0 || !callR<bool>(M(kof(dw), "TryGetValue", 2), dw, "TryGetValue", id, &wi) || !wi) return nullptr; return G<Obj*>(wi, "netInfo"); };
    auto wstar = [&](int id) { Obj* nw = wnet(id); return nw ? (int)G<uint8_t>(nw, "Star") : 0; };
    auto wexp = [&](int id) { Obj* nw = wnet(id); return nw ? G<int>(nw, "Exp") : 0; };
    std::string seal = sealOf(ch, mw, sw);
    lobSend("{\"op\":\"coop_info\",\"info\":{\"seal\":" + jq(seal) + ",\"lv\":" + std::to_string(lv) + ",\"power\":" + std::to_string(bp) + ",\"char\":" + std::to_string(ch) + ",\"st\":" + jq(st) +
            ",\"main\":" + std::to_string(mw) + ",\"mainStar\":" + std::to_string(wstar(mw)) + ",\"mainExp\":" + std::to_string(wexp(mw)) + ",\"sub\":" + std::to_string(sw) + ",\"subStar\":" + std::to_string(wstar(sw)) + ",\"subExp\":" + std::to_string(wexp(sw)) + "}}"); }

// ---------------------------------------------------------------- opening screens
static void coopLoad(const char* name, void* fn) {
    static const Method* lu = gen(M(K("UIManager"), "LoadUI", 2, "String"), {"OrangeUIBase"}); Obj* um = single("UIManager");
    Obj* cb = lu && um ? mkdel(paramClass(lu, 1), um, fn) : nullptr;   // the delegate's target must not be null
    if (!cb) { L("online: can't open %s (%p %p %p)", name, lu, um, cb); return; }
    L("online: opening %s", name); invk(lu, um, "LoadUI<OrangeUIBase>", name, cb); }
static void closeUi(Ref& r) { if (live(r)) C(r.o, "OnClickCloseBtn"); r = nullptr; }
static void goCheckLoaded(Obj* target, Obj* ui, const Method*) {
    L("online: GoCheckUI for stage %d (mode %d)", g_co.goStage, g_co.goMode); invk(M(K("GoCheckUI"), "Setup", 2, "Int32"), ui, "GoCheckUI.Setup", g_co.goStage, 0);
    g_co.goUi = ui;
    if (g_co.goMode == 2) { Obj* b = G<Obj*>(ui, "GoButton"); if (b) setActive(call0(b, "get_gameObject"), false); }   // loadout only: the room starts the stage
    if (g_co.goMode == 1) g_co.goFrames = 45; }   // the room's stage: go once the screen has set up
static void openGoCheck(int stage, int mode) {
    g_co.goStage = stage; g_co.goMode = mode;
    const Method* lu = gen(M(K("UIManager"), "LoadUI", 2, "String"), {"GoCheckUI"}); Obj* um = single("UIManager");
    Obj* cb = lu && um ? mkdel(paramClass(lu, 1), um, (void*)goCheckLoaded) : nullptr;
    if (!cb) { L("online: can't open GoCheckUI"); return; } invk(lu, um, "LoadUI<GoCheckUI>", "UI_GoCheck", cb); }

// ---- stage select
static const char* kSelHide[] = {"rewardUnit", "rewardUnitWithAmount", "extraUnitText", "StageUnit", "RightPanel/ImgRewardBg/ImgReward/BonusInfoTag", "BottomPanel/BtnSwee", "BottomPanel/BtnJoinRandom", "BonusInfoSubMenu"};
static void selPick(int idx) {
    Obj* ui = g_co.sel; if (!live(g_co.sel) || idx < 0 || idx >= (int)g_co.ids.size()) return;
    Obj* content = trFind(uiTr(ui), "ScrollViewStage/Content");
    for (size_t k = 0; k < g_co.ids.size(); k++) { Obj* t = trFind(content, ("XDCoopStage_" + std::to_string(k)).c_str()); Obj* go = t ? call0(t, "get_gameObject") : nullptr; if (!go) continue;
        bool on = (int)k == idx; setActive(goFind(go, "Sub"), !on); setActive(goFind(go, "Main"), on); setSize(go, on ? 425 : 225, on ? 248 : 131); }
    int id = g_co.ids[idx]; g_co.stage = id; Obj* row = stageRow(id); if (!row) return;
    stext(ui, "RightPanel/textStageName", stageName(row));
    int rank = G<int>(row, "n_RANK"); stext(ui, "RightPanel/textLvReqTitle/textLvReq", std::to_string(rank > 0 ? rank : 1));
    stext(ui, "RightPanel/textCp", std::to_string(G<int>(row, "n_CP")));
    int stars = stageStars(id);
    for (int k = 0; k < 3; k++) { int c = G<int>(row, ("n_CLEAR" + std::to_string(k + 1)).c_str()), v = G<int>(row, ("n_CLEAR_VALUE" + std::to_string(k + 1)).c_str());
        std::string p = "RightPanel/clearStar" + std::to_string(k);
        setActive(goFind(ui, p.c_str()), c > 0); if (c > 0) stext(ui, (p + "/clearText" + std::to_string(k)).c_str(), rep(loc(("STAGE_CLEAR_VALUE_" + std::to_string(c)).c_str()), "{0}", std::to_string(v))); }
    rewardsInto(goFind(ui, "rewardUnit"), trFind(uiTr(ui), "RightPanel/HorizontalScroll/Viewport/Content"), G<int>(row, "n_GET_REWARD"));
    L("online: co-op stage %d picked (%d stars)", id, stars); }
static void selSetup(Obj* ui) {
        g_co.sel = ui; translateCoop(ui); for (auto p : kSelHide) setActive(goFind(ui, p), false);
        stext(ui, "BottomPanel/BtnCreateSingleRoom/Text", loc("CORP_SINGLEPLAY"));
        stext(ui, "BottomPanel/TextRewardValue", std::to_string(kCoopRewards) + "/" + std::to_string(kCoopRewards));
        g_co.ids = coopStageIds(); Obj* tmpl = goFind(ui, "StageUnit"); Obj* content = trFind(uiTr(ui), "ScrollViewStage/Content"); clearClones(content); int pick = 0;
        for (size_t i = 0; i < g_co.ids.size(); i++) { int id = g_co.ids[i]; Obj* row = stageRow(id); Obj* go = cloneUnder(tmpl, content, "XDCoopStage_" + std::to_string(i)); if (!go || !row) continue;
            Obj* spr = sprite("texture/2d/stage/icon", str(G<Obj*>(row, "s_ICON"))); simg(go, "Sub/imgStage_S", spr); simg(go, "Main/imgStage_M", spr);
            stext(go, "Sub/textSageName_S", stageName(row)); int st = stageStars(id); Klass* sk = cls("StarClearComponent");
            for (const char* p : {"Sub/imgStar_S", "Main/imgStar_M"}) if (Obj* s = getComp(goFind(go, p), sk)) C(s, "SetActiveStar", st);   // the row's lit stars (imgStarBg_* draws into the same row)
            if (id == g_co.stage) pick = (int)i; }
        L("online: co-op stage select, %d stages", (int)g_co.ids.size()); selPick(pick); }
static void selLoaded(Obj* target, Obj* ui, const Method*) { SAFE("co-op stage select", selSetup(ui)); }

// ---- room list
static void rselFill() {
    Obj* ui = g_co.rsel; if (!live(g_co.rsel)) return; Obj* content = trFind(uiTr(ui), "Scroll View/Viewport/Content"); clearClones(content); Obj* tmpl = goFind(ui, "RoomSelectUnit");
    int n = 0; for (auto& r : g_co.rooms.a) { Obj* go = cloneUnder(tmpl, content, "XDCoopRoom_" + std::to_string(n++)); if (!go) continue; Obj* row = stageRow((int)r["stage"].num());
        stext(go, "textRoomName", r["name"].str()); stext(go, "textRoomLevel", (row ? stageName(row) : std::string()) + "    " + std::to_string(r["members"].a.size()) + "/" + std::to_string((int)r["max"].num())); }
    setActive(goFind(ui, "CanvasNoResultMsg"), n == 0); }
static void rselSetup(Obj* ui) {
        g_co.rsel = ui; translateCoop(ui); for (const char* p : {"RoomSelectUnit", "TestCreateRoom", "BtnJoinRandom"}) setActive(goFind(ui, p), false);
        stext(ui, "TextRewardTitle/frameBG/TextRewardValue", std::to_string(kCoopRewards) + "/" + std::to_string(kCoopRewards));
        g_co.rooms = json::V(); rselFill(); lobSend("{\"op\":\"coop_list\",\"stage\":" + std::to_string(g_co.stage) + "}"); }
static void rselLoaded(Obj* target, Obj* ui, const Method*) { SAFE("co-op room list", rselSetup(ui)); }

// ---- create a room
static void createShow() {
    Obj* ui = g_co.create; if (!live(g_co.create)) return; Obj* row = stageRow(g_co.pickStage);
    stext(ui, "EnhanceScrollViewType/XDCoopSelType/Text", loc("MULTIPLAYER_ROOM_TYPE_0"));
    stext(ui, "EnhanceScrollViewStage/XDCoopSelStage/Text", row ? stageName(row) : "?");
    stext(ui, "EnhanceScrollViewLv/XDCoopSelLv/Text", "1"); }
static void createSetup(Obj* ui) {
        g_co.create = ui; g_co.pickStage = g_co.stage; translateCoop(ui); Obj* tmpl = goFind(ui, "SelectionUnit"); setActive(tmpl, false); Klass* ek = cls("EnhanceScrollView");
        const char* views[3][2] = {{"EnhanceScrollViewType", "XDCoopSelType"}, {"EnhanceScrollViewStage", "XDCoopSelStage"}, {"EnhanceScrollViewLv", "XDCoopSelLv"}};
        for (auto& v : views) { Obj* view = goFind(ui, v[0]); setEnabled(getComp(view, ek), false); Obj* go = cloneUnder(tmpl, call0(view, "get_transform"), v[1]);   // one item each, in the middle
            if (go) { V2 z{0, 0}; C(call0(go, "get_transform"), "set_anchoredPosition", z); } }
        std::string nm = rep(rep(loc("ROOM_TITLE"), "{0}", g_onl["name"].str()), "{1}", ""); for (size_t q; (q = nm.find("â")) != std::string::npos;) nm.replace(q, 3, "'");   // the name box drops the curly apostrophe   // as the original: ROOM_TITLE with the player's name
        if (Obj* in = getComp(goFind(ui, "InputFieldRoomName"), clsNs("UnityEngine.UI", "InputField"))) C(in, "set_text", (Obj*)il2cpp_string_new(nm.c_str()));
        if (Obj* t = getComp(goFind(ui, "Toggle/TogglePublic"), clsNs("UnityEngine.UI", "Toggle"))) C(t, "set_isOn", true);
        createShow(); }
static void createLoaded(Obj* target, Obj* ui, const Method*) { SAFE("co-op create room", createSetup(ui)); }
static void createOk() {
    Obj* ui = g_co.create; std::string nm; bool pub = true;
    if (Obj* in = getComp(goFind(ui, "InputFieldRoomName"), clsNs("UnityEngine.UI", "InputField"))) nm = str(call0(in, "get_text"));
    if (Obj* t = getComp(goFind(ui, "Toggle/TogglePublic"), clsNs("UnityEngine.UI", "Toggle"))) pub = C<bool>(t, "get_isOn");
    g_co.stage = g_co.pickStage; lobSend("{\"op\":\"coop_create\",\"stage\":" + std::to_string(g_co.stage) + ",\"name\":" + jq(nm) + ",\"public\":" + (pub ? "true" : "false") + "}");
    closeUi(g_co.create); }

// ---- the room
static void roomShow() {
    Obj* ui = g_co.room; if (!live(g_co.room)) return; json::V& r = g_co.croom; int stage = (int)r["stage"].num(); Obj* row = stageRow(stage); bool host = amHost();
    Obj* content = trFind(uiTr(ui), "Scroll View/Viewport/Content"); clearClones(content); Obj* tmpl = goFind(ui, "MemberInfo"); int i = 0;
    for (auto& m : r["members"].a) { Obj* go = cloneUnder(tmpl, content, "XDCoopMember_" + std::to_string(i++)); if (!go) continue;
        stext(go, "textPlayerName", m["name"].str()); stext(go, "textReward", ""); stext(go, "textPowerValue", std::to_string((int)m["info"]["power"].num()));
        setActive(goFind(go, "imgReadyBg"), m["ready"].b && m["name"].str() != r["host"].str());
        const json::V& in = m["info"]; Klass* ck = cls("CommonIconBase");
        weaponIcon(getComp(goFind(go, "CommonIconBaseSmall (2)"), ck), (int)in["main"].num(), (int)in["mainStar"].num(), (int)in["mainExp"].num(), 1);
        weaponIcon(getComp(goFind(go, "CommonIconBaseSmall (3)"), ck), (int)in["sub"].num(), (int)in["subStar"].num(), (int)in["subExp"].num(), 2);
        standInto(trFind(call0(go, "get_transform"), "stMask/stParent"), in["st"].str()); }
    if (row) { stext(ui, "Right/StagePanel/View/Content/imgStageNameBg0/textStageName", stageName(row));
        int rank = G<int>(row, "n_RANK"); stext(ui, "Right/StagePanel/View/Content/imgStageNameBg0/textLvReq", loc("RANK_REQUIRE") + std::to_string(rank > 0 ? rank : 1));
        stext(ui, "Top/textCp", std::to_string(G<int>(row, "n_CP")));
        if (stage != g_co.roomRewards) { g_co.roomRewards = stage; rewardsInto(goFind(ui, "rewardUnit"), trFind(uiTr(ui), "Right/StagePanel/View/Content/HorizontalScroll/Viewport/Content"), G<int>(row, "n_GET_REWARD")); } }
    stext(ui, "Right/StagePanel/View/Content/imgStageNameBg0/textPrivate", loc(r["public"].b ? "ROOM_PUBLIC" : "ROOM_PRIVATE"));
    stext(ui, "Right/StagePanel/View/Content/TextRewardCount", std::to_string(kCoopRewards) + "/" + std::to_string(kCoopRewards));
    setActive(goFind(ui, "Bottom/BottomBg/BtnStart"), host); setActive(goFind(ui, "Bottom/BottomBg/BtnStart2"), !host);
    if (!host) stext(ui, "Bottom/BottomBg/BtnStart2/Text", loc(g_co.ready ? "COMMON_CANCEL" : "UI_ROOM_SELECT_READY")); }
static void roomTab(bool invite) { Obj* ui = g_co.room; setActive(goFind(ui, "Right/InvitePanel"), invite); setActive(goFind(ui, "Right/StagePanel"), !invite); }
static void roomSetup(Obj* ui) {
        g_co.room = ui; g_co.roomRewards = 0; translateCoop(ui);
        for (const char* p : {"MemberInfo", "friendUnit", "rewardUnit", "extraUnitText", "BonusInfoSubMenu", "Right/StagePanel/View/Content/ImgRewardBg/BonusInfoTag"}) setActive(goFind(ui, p), false);
        roomTab(false); roomShow(); L("online: co-op room %s", g_co.croom["name"].str().c_str()); }
static void roomLoaded(Obj* target, Obj* ui, const Method*) { SAFE("co-op room", roomSetup(ui)); }

// ---------------------------------------------------------------- in the stage: the other players (step 3)
// Each player plays their own character. The others are spawned with Offline's OrangeBattleServerManager.SpawnPlayer
// (from the loadout each sent with their card) as OrangeNetCharacters, and moved by the input records their game
// sends every logic tick: Offline's own InputInfo diff format (MakeRuntimeDiff / RecordByRuntimeDiff on the sender,
// OrangeNetCharacter.RecvNetworkRuntimeData on the receiver), with the sender's position for correction.
// For now each game runs its own enemies.
struct Peer { std::string seal; bool spawning = false, spawned = false, failed = false; std::deque<std::string> pending;
    sockaddr_in ua{}; bool hasUa = false; float lastDirect = -100, heardAt = -100;   // their UDP address; when a packet last came straight from them; when they last said they hear us directly
    int lastNo = 0, theyHave = 0; std::map<int, V2> posByNo; };       // their records taken in order; how many of mine they have; their position per record
struct Rec { int no; std::string b64; float x, y; };
static std::deque<Rec> g_unacked; static float g_hiNext = 0; static int g_udpDirect = 0, g_udpRelay = 0, g_udpGot = 0, g_smooth = 0;
static int g_snaps = 0, g_remoteShots = 0, g_hurtBlocked = 0; static bool g_syncOk = true;
static void hostHp();
static std::map<std::string, Peer> g_peers; static bool g_stageNet = false; static Ref g_prevSend; static int g_sent = 0, g_fed = 0;
static int g_soSent = 0, g_soRun = 0; static bool g_coHost = false, g_applying = false; static float g_hpNext = 0; static std::map<std::string, std::pair<int, V3>> g_hpSent; static int g_srSent = 0, g_srRun = 0;   // enemies: the room's host runs them (below)
static Obj* newObj(const char* k, const char* hint = nullptr) { Klass* kk = K(k); Obj* o = kk ? il2cpp_object_new(kk) : nullptr; if (o && !hint) C(o, ".ctor"); return o; }
static void peersFromRoom() {
    g_peers.clear(); std::string me = g_onl["name"].str();
    for (auto& m : g_co.croom["members"].a) if (m["name"].str() != me) g_peers[m["name"].str()].seal = m["info"]["seal"].str();
    g_stageNet = !g_peers.empty(); g_prevSend = nullptr; g_sent = g_fed = 0; g_coHost = amHost(); g_hpSent.clear(); g_hpNext = 0; g_srSent = g_srRun = 0; g_soSent = g_soRun = 0; g_snaps = g_remoteShots = g_hurtBlocked = 0; g_unacked.clear(); g_hiNext = 0; g_udpDirect = g_udpRelay = g_udpGot = g_smooth = 0; g_syncOk = true; L("online: co-op stage with %d other player(s)", (int)g_peers.size()); }
static Obj* mainOC() { return S("StageLib.StageUpdate", "GetMainPlayerOC"); }
static void feedInput(Obj* oc, const std::string& b64) {
    Obj* bytes = SH("System.Convert", "FromBase64String", "String", b64.c_str()); if (!bytes) return;
    Obj* ms = newObj("System.IO.MemoryStream", "x"); CH(ms, ".ctor", "Byte[]", bytes);
    Obj* br = newObj("System.IO.BinaryReader", "x"); CH(br, ".ctor", "Stream", ms);
    CH(oc, "RecvNetworkRuntimeData", "BinaryReader", br); g_fed++; }
static void spawnPeer(const std::string& name, Peer& p, Obj* me) {
    p.spawning = true; Obj* obsm = single("OrangeBattleServerManager"); Obj* ph = single("PlayerHelper");
    Obj* seal = !p.seal.empty() && ph ? invk(M(K("PlayerHelper"), "ParserUnsealedBattleSetting", 1), ph, "ParserUnsealedBattleSetting", p.seal.c_str()) : nullptr;
    if (!obsm || !seal) { p.failed = true; L("online: can't spawn %s (no loadout)", name.c_str()); return; }
    int8_t team = (int8_t)C<int>(obsm, "GetMainPlayerTeam");
    Obj* mi = newObj("MemberInfo", "x"); invk(M(K("MemberInfo"), ".ctor", 4), mi, "MemberInfo", name.c_str(), name.c_str(), team, seal);
    if (Obj* list = G<Obj*>(obsm, "ListMemberInfo")) C(list, "Add", mi);
    V3 at = pos(tfm(me)), off{0, 0, 0};
    invk(M(K("OrangeBattleServerManager"), "SpawnPlayer", 6), obsm, "SpawnPlayer", mi, true, at, off, false, nullptr);
    L("online: spawning %s beside you", name.c_str()); }
// Where the other player is: each of their records carries their position after that tick. The character here is
// compared with the position for the record it has just played (InputStorage keeps it), so network delay never counts as
// an error, and any real difference is closed smoothly (a quarter of it per frame; a jump of 3 or more is taken at once).
static void smoothPeer(const std::string& name, Obj* oc, Peer& p) {
    Obj* is = single("InputStorage"); Obj* inf = is ? CH(is, "GetInputInfo", "String", il2cpp_string_new(name.c_str())) : nullptr; if (!inf) return;
    auto it = p.posByNo.find(G<int>(inf, "nRecordNO")); if (it == p.posByNo.end()) return;
    Obj* tr = tfm(oc); if (!tr) return; V3 cur = pos(tr); V3 to{it->second.x, it->second.y, cur.z}; float d = mag(cur - to); if (d < 0.03f) return;
    V3 nx = d >= 3 ? to : cur + (to - cur) * 0.25f;
    if (Obj* ctl = C(oc, "get_Controller")) invk(M(kof(ctl), "SetLogicPosition", 2), ctl, "SetLogicPosition", (int)lroundf(nx.x * 1000), (int)lroundf(nx.y * 1000));
    C(tr, "set_position", nx); if (++g_smooth == 1 || g_smooth % 500 == 0) L("online: %d position nudges (last %.2f)", g_smooth, d); }
static void udpToPeers(const std::string& payload) {   // straight to each player who answers directly, through the lobby for the rest
    std::string me = g_onl["name"].str(), direct = "{\"t\":\"d\",\"f\":" + jq(me) + ",\"d\":" + payload + "}"; bool relay = false; float t = now();
    for (auto& [name, p] : g_peers) { if (p.hasUa) udpSend(p.ua, direct); if (!p.hasUa || t - p.heardAt > 2) relay = true; }   // relayed until they confirm our direct packets arrive
    if (relay && g_udpLobbyOk) { udpSend(g_udpLobby, "{\"t\":\"r\",\"id\":" + std::to_string(g_lobId) + ",\"key\":" + jq(g_lobKey) + ",\"d\":" + payload + "}"); g_udpRelay++; } else g_udpDirect++; }
static void applyHp(const json::V& d);
static void udpOn(const sockaddr_in& from, const std::string& raw) {
    json::V m; if (!json::parse(raw, m)) return; std::string t = m["t"].str();
    if (t == "peers") { for (auto& e : m["p"].a) { auto it = g_peers.find(e["n"].str()); if (it == g_peers.end() || e["a"].a.size() < 2) continue;
            sockaddr_in a; if (udpAddr(e["a"].a[0].str(), (int)e["a"].a[1].num(), a)) { if (!it->second.hasUa || !sameAddr(a, it->second.ua)) L("online: %s is at %s:%d", e["n"].str().c_str(), e["a"].a[0].str().c_str(), (int)e["a"].a[1].num()); it->second.ua = a; it->second.hasUa = true; } }
        return; }
    if (t != "d") return; auto it = g_peers.find(m["f"].str()); if (it == g_peers.end()) return; Peer& p = it->second; const json::V& d = m["d"];
    if (!sameAddr(from, g_udpLobby)) { if (p.lastDirect < 0) L("online: %s reaches us directly", m["f"].str().c_str()); p.lastDirect = now(); }
    std::string k = d["k"].str();
    if (k == "in") {
        int have = (int)d["a"][g_onl["name"].str().c_str()].num(); if (have > p.theyHave) p.theyHave = have;
        for (auto& n : d["dv"].a) if (n.str() == g_onl["name"].str()) { if (p.heardAt < 0) L("online: %s hears us directly", m["f"].str().c_str()); p.heardAt = now(); }
        for (auto& e : d["r"].a) { if (e.a.size() < 4) continue; int no = (int)e.a[0].num(); if (no != p.lastNo + 1) continue;   // in order only: a gap is resent
            p.pending.push_back(e.a[1].str()); p.posByNo[no] = V2{(float)e.a[2].num(), (float)e.a[3].num()}; p.lastNo = no; g_udpGot++; }
        while (!p.posByNo.empty() && p.posByNo.begin()->first < p.lastNo - 600) p.posByNo.erase(p.posByNo.begin()); }
    else if (k == "hp" && !g_coHost) SAFE("enemy hp", applyHp(d)); }
static void udpFrame() {   // every frame in a co-op stage
    std::deque<std::pair<sockaddr_in, std::string>> in; { std::lock_guard<std::mutex> lk(g_udpMx); in.swap(g_udpIn); }
    for (auto& [from, raw] : in) SAFE("udp message", udpOn(from, raw));
    float t = now(); if (t >= g_hiNext) { g_hiNext = t + 1; udpHi();
        static float logNext = 0; if (t >= logNext) { logNext = t + 15; L("online: UDP %d direct / %d relayed packets sent, %d records in, %zu waiting for their ack", g_udpDirect, g_udpRelay, g_udpGot, g_unacked.size()); } } }
static void stageFrame() {
    if (!g_stageNet) return; SAFE("udp", udpFrame()); Obj* me = mainOC(); if (!me || !alive(me)) return;
    if (g_coHost) SAFE("enemy hp", hostHp());
    for (auto& [name, p] : g_peers) {
        if (!p.spawning) { SAFE("spawn", spawnPeer(name, p, me)); continue; }
        Obj* oc = p.failed ? nullptr : S("StageLib.StageUpdate", "GetPlayerByID", name.c_str()); if (!oc) continue;
        if (!p.spawned) { p.spawned = true; L("online: %s is in the stage", name.c_str()); }
        while (!p.pending.empty()) { SAFE("input", feedInput(oc, p.pending.front())); p.pending.pop_front(); }
        SAFE("position", smoothPeer(name, oc, p)); } }
static void (*o_NetUpd)(Obj*, const Method*);
// The online game's per-record character state (OcSyncData): current weapon, each weapon's and skill's charge and last-use
// timers and ammo, and the buff gauge. OrangeNetCharacter.UpdateValueNet applies it on the other side (weapon switches);
// the online game's code that filled it on the sender is gone from Offline, so it's filled here from the local player.
static Obj* arrAt(Obj* a, int i) { return a && i < *(int32_t*)((char*)a + 0x18) ? ((Obj**)((char*)a + 0x20))[i] : nullptr; }
static Obj* timerCopy(Obj* t) { Obj* c = newObj("UpdateTimer"); if (t && c) { P<float>(c, "fNowTime", G<float>(t, "fNowTime")); P<bool>(c, "bStarted", G<bool>(t, "bStarted")); } return c; }
static void fillSync(Obj* self, Obj* sync) {
    Obj* tm = G<Obj*>(sync, "dicUpdateTimer"); Obj* in = G<Obj*>(sync, "dicIntParams"); Obj* st = G<Obj*>(sync, "dicStringParams"); if (!tm || !in) { g_syncOk = false; L("online: no sync dictionaries"); return; }
    for (Obj* d : {tm, in}) { const Method* mt = M(kof(d), "set_Item", 2); if (!mt || !*(void**)mt) { g_syncOk = false; L("online: can't fill the weapon sync"); return; } }
    auto slot = [&](Obj* ws, int charge, int last, int magz) { if (!ws) return;
        C(tm, "set_Item", charge, timerCopy(G<Obj*>(ws, "ChargeTimer"))); C(tm, "set_Item", last, timerCopy(G<Obj*>(ws, "LastUseTimer"))); C(in, "set_Item", magz, (int)G<float>(ws, "MagazineRemain")); };
    Obj* w = G<Obj*>(self, "PlayerWeapons"); Obj* s = G<Obj*>(self, "PlayerSkills");
    slot(arrAt(w, 0), 1, 2, 1024); slot(arrAt(w, 1), 4, 8, 2048); slot(arrAt(s, 0), 16, 32, 4096); slot(arrAt(s, 1), 64, 128, 8192);
    C(in, "set_Item", 16384, G<int>(self, "_currentWeapon"));
    Obj* pbm = G<Obj*>(self, "selfBuffManager"); C(in, "set_Item", 32768, pbm ? G<int>(pbm, "nMeasureNow") : 0);
    if (st) C(st, "set_Item", 1048576, il2cpp_string_new("")); }
static void sendInput(Obj* self) {
    if (self != mainOC()) return; Obj* is = single("InputStorage"); Obj* pid = C(self, "get_sPlayerID"); Obj* cur = is && pid ? CH(is, "GetInputInfo", "String", pid) : nullptr; if (!cur) return;
    Obj* snap = newObj("InputInfo"); C(cur, "CopyTo", snap); P<V3>(snap, "UpdatePos", pos(tfm(self)));
    P<V3>(snap, "ShootDir", C<V3>(self, "get_ShootDirection"));   // the aim: Offline never fills it, and without it the other side shoots straight up
    P<int>(snap, "nRecordNO", g_sent + 1);   // the receiver takes a record only if its number is higher than the last (InputStorage.CheckInputDataNO); solo play never numbers them
    P<Obj*>(snap, "tOcSyncData", newObj("OcSyncData"));   // its own each time (CopyTo shares the live one, and the diff would see no change)
    if (g_syncOk) SAFE("weapon sync", fillSync(self, G<Obj*>(snap, "tOcSyncData")));
    if (!g_prevSend.o) { g_prevSend = newObj("InputInfo"); P<Obj*>(g_prevSend.o, "tOcSyncData", newObj("OcSyncData")); }
    int a = 0, b = 0; invk(M(K("InputInfo"), "MakeRuntimeDiff", 3), snap, "MakeRuntimeDiff", g_prevSend.o, &a, &b);
    Obj* ms = newObj("System.IO.MemoryStream"); Obj* bw = newObj("System.IO.BinaryWriter", "x"); CH(bw, ".ctor", "Stream", ms);
    invk(M(K("InputInfo"), "RecordByRuntimeDiff", 3), snap, "RecordByRuntimeDiff", bw, a, b); C(bw, "Flush");
    Obj* s64 = SH("System.Convert", "ToBase64String", "Byte[]", C(ms, "ToArray")); if (!s64) return;
    V3 me = pos(tfm(self)); g_unacked.push_back(Rec{g_sent + 1, str(s64), me.x, me.y}); g_prevSend = snap;
    // every record the others don't have yet goes in each packet (oldest 40), so a lost packet is made good by the next one
    int all = INT32_MAX; for (auto& [n, p] : g_peers) all = std::min(all, p.theyHave); while (!g_unacked.empty() && g_unacked.front().no <= all) g_unacked.pop_front();
    if (g_unacked.size() > 600) { g_unacked.pop_front(); static bool once = false; if (!once) { once = true; L("online: the other players stopped confirming records"); } }
    std::string rs, acks; char nb[96]; int cnt = 0;
    for (auto& x : g_unacked) { if (cnt++ == 40) break; snprintf(nb, sizeof nb, ",%.3f,%.3f]", x.x, x.y); rs += (rs.empty() ? "[" : ",[") + std::to_string(x.no) + "," + jq(x.b64) + nb; }
    std::string dv; float tn = now(); for (auto& [n, p] : g_peers) { acks += (acks.empty() ? "" : ",") + jq(n) + ":" + std::to_string(p.lastNo); if (tn - p.lastDirect < 2) dv += (dv.empty() ? "" : ",") + jq(n); }
    udpToPeers("{\"k\":\"in\",\"r\":[" + rs + "],\"a\":{" + acks + "},\"dv\":[" + dv + "]}");
    if (++g_sent == 1 || g_sent % 600 == 0) L("online: %d input records sent, %d fed", g_sent, g_fed); }
// Shots: OrangeCharacter.CreateBulletDetail makes bullets only for the local player; in the online game each player's
// bullets were sent over the network instead (that sender is gone from Offline). The other players' characters replay
// their inputs, so their shots are let through here and play out on this screen too.
static void (*o_CBD)(Obj*, Obj*, const Method*);
static void h_CBD(Obj* self, Obj* det, const Method* m) {
    if (!g_stageNet || !self || self == mainOC() || C<bool>(self, "get_IsLocalPlayer") || !strcmp(il2cpp_class_get_name(kof(self)), "OrangeNPCCharacter")) { o_CBD(self, det, m); return; }
    struct Back { Obj* o; ~Back() { C(o, "set_IsLocalPlayer", false); } };
    C(self, "set_IsLocalPlayer", true); { Back b{self}; o_CBD(self, det, m); }
    if (++g_remoteShots == 1 || g_remoteShots % 100 == 0) L("online: %d shots by the other players", g_remoteShots); }
static void h_NetUpd(Obj* self, const Method* m) { o_NetUpd(self, m); if (g_stageNet && self) SAFE("send input", sendInput(self)); }

// ---- enemies: the room's host runs them, as in the online game. Every enemy asks EnemyControllerBase.CheckHost() before
// it decides anything; on the other players it answers no, so their enemies only do what the host's did. The host's
// enemy and enemy-bullet state changes go through StageUpdate.RegisterSendAndRun / RegisterSyncBulletSendAndRun (the
// online game's send-and-run; Offline only runs them), and are copied to the others, who run the same calls. The host
// also sends enemy HP a few times a second; a player whose enemy has more HP takes the difference through the
// online game's own HP sync (EnemyControllerBase.ObjCtrl_SyncHP: a hurt for that amount, so deaths play normally).
static bool (*o_CheckHost)(Obj*, const Method*);
static bool h_CheckHost(Obj* self, const Method* m) { if (g_stageNet && !g_coHost) return false; return o_CheckHost(self, m); }
typedef void (*RegFn)(Obj*, int, Obj*, bool, const Method*);
static RegFn o_RegSR, o_RegBullet;
static void relayReg(int t, Obj* id, int n, Obj* other) {
    if (!g_stageNet || !g_coHost || g_applying || !id) return;
    lobSend("{\"op\":\"relay\",\"d\":{\"k\":\"sr\",\"t\":" + std::to_string(t) + ",\"id\":" + jq(str(id)) + ",\"n\":" + std::to_string(n) + ",\"o\":" + jq(other ? str(other) : "") + "}}");
    if (++g_srSent == 1 || g_srSent % 200 == 0) L("online: %d enemy updates sent", g_srSent); }
static void h_RegSR(Obj* id, int n, Obj* o, bool b, const Method* m) { o_RegSR(id, n, o, b, m); SAFE("relay", relayReg(0, id, n, o)); }
static void h_RegBullet(Obj* id, int n, Obj* o, bool b, const Method* m) { o_RegBullet(id, n, o, b, m); SAFE("relay", relayReg(1, id, n, o)); }
static void runReg(const json::V& d) {   // another player's host enemy update, run here
    RegFn f = d["t"].num() == 1 ? o_RegBullet : o_RegSR; if (!f) return;
    g_applying = true; f(il2cpp_string_new(d["id"].str().c_str()), (int)d["n"].num(), il2cpp_string_new(d["o"].str().c_str()), true, nullptr); g_applying = false;
    if (++g_srRun == 1 || g_srRun % 200 == 0) L("online: %d enemy updates run", g_srRun); }
static void hostHp() {   // host: enemy HP and position to the others when they change (many enemy types move on their own logic)
    float t = now(); if (t < g_hpNext) return; g_hpNext = t + 0.1f;
    Obj* list = S("StageLib.StageUpdate", "get_runEnemys"); int n = list ? count(list) : 0; std::string l; int k = 0;
    for (int i = 0; i < n; i++) { Obj* ec = C(list, "get_Item", i); Obj* e = ec ? G<Obj*>(ec, "mEnemy") : nullptr; if (!e || !alive(e)) continue;
        Obj* id = G<Obj*>(e, "sNetSerialID"); if (!id) continue; std::string sid = str(id); int hp = oint(G<OInt>(e, "Hp")); V3 at = pos(tfm(e));
        auto it = g_hpSent.find(sid); if (it != g_hpSent.end() && it->second.first == hp && mag(at - it->second.second) < 0.03f) continue; g_hpSent[sid] = {hp, at};
        char b[96]; snprintf(b, sizeof b, ",%d,%.3f,%.3f,%.3f]", hp, at.x, at.y, at.z); l += (k++ ? "," : "") + std::string("[") + jq(sid) + b; }
    if (k) udpToPeers("{\"k\":\"hp\",\"l\":[" + l + "]}"); }   // the newest wins: UDP, no resends
static int g_posSet = 0, g_hpSet = 0;

// ---- stage events: lock areas (LockRangeEvent), enemy spawn points (EnemyEventPoint), stage objects such as moving
// platforms and items (MapObjEvent), teleports (StageCtrlEvent). In the online game each reported its change with
// StageUpdate.SyncStageObj(id, key, msg), which Offline left empty; the other games ran it through
// StageUpdate.OnSyncStageObj. Now every player's reports go to the others, who run them the same way (a report that
// arrives while running one is not sent on, so nothing bounces back).
typedef void (*SyncFn)(Obj*, int, Obj*, bool, bool, const Method*);
static SyncFn o_SyncSO;
static void h_SyncSO(Obj* id, int n, Obj* msg, bool a, bool b, const Method* m) {
    o_SyncSO(id, n, msg, a, b, m);
    if (!g_stageNet || g_applying || !id) return;
    SAFE("event relay", lobSend("{\"op\":\"relay\",\"d\":{\"k\":\"so\",\"id\":" + jq(str(id)) + ",\"n\":" + std::to_string(n) + ",\"m\":" + jq(msg ? str(msg) : "") + "}}"));
    if (++g_soSent == 1 || g_soSent % 100 == 0) L("online: %d stage events sent (last %s/%d)", g_soSent, str(id).c_str(), n); }
static void runSO(const json::V& d) {
    Obj* su = S("StageLib.StageResManager", "GetStageUpdate"); if (!su) return; static const Method* on = M(K("StageLib.StageUpdate"), "OnSyncStageObj", 3, "String,Int32,String");
    g_applying = true; invk(on, su, "OnSyncStageObj", d["id"].str().c_str(), (int)d["n"].num(), d["m"].str().c_str()); g_applying = false;
    if (++g_soRun == 1 || g_soRun % 100 == 0) L("online: %d stage events run (last %s/%d)", g_soRun, d["id"].str().c_str(), (int)d["n"].num()); }
static void applyHp(const json::V& d) {   // the host's enemy HP and positions: positions set, any HP difference taken as a hurt
    Obj* su = S("StageLib.StageResManager", "GetStageUpdate"); if (!su) return;
    static int msgs = 0; if (++msgs % 100 == 1) L("online: %d enemy HP/position messages, %d positions set, %d HP hurts", msgs, g_posSet, g_hpSet);
    for (auto& e : d["l"].a) { if (e.a.size() < 2) continue; std::string id = e.a[0].str(); int hp = (int)e.a[1].num();
        Obj* sob = C(su, "GetSOBByNetSerialID", id.c_str()); if (!sob || !alive(sob)) continue; int mine = oint(G<OInt>(sob, "Hp"));
        if (e.a.size() >= 5 && mine > 0) { V3 at{(float)e.a[2].num(), (float)e.a[3].num(), (float)e.a[4].num()}; Obj* tr = tfm(sob); if (tr && mag(pos(tr) - at) > 0.02f) { C(tr, "set_position", at); g_posSet++; } }   // the host's position
        if (mine <= hp || mine < 1) continue; const Method* sync = M(kof(sob), "ObjCtrl_SyncHP", 2, nullptr, true); if (!sync) continue;
        Obj* ins = newObj("StageLib.StageCtrlInsTruction"); P<float>(ins, "nParam2", (float)(mine - hp)); g_applying = true; invk(sync, sob, "ObjCtrl_SyncHP", ins, id.c_str()); g_applying = false; g_hpSet++; } }
// On the other players, enemies take only the host's damage (above): their own hits on an enemy do nothing there, as in the
// online game, so an enemy can't die on one screen and live on the host's. Every enemy hurt goes through BaseHurt.
static OInt (*o_BaseHurt)(Obj*, Obj*, const Method*);
static OInt h_BaseHurt(Obj* self, Obj* hpp, const Method* m) {
    if (g_stageNet && !g_coHost && !g_applying) { if (++g_hurtBlocked == 1 || g_hurtBlocked % 200 == 0) L("online: %d local enemy hits left to the host", g_hurtBlocked); return OInt{}; }
    return o_BaseHurt(self, hpp, m); }

// ---------------------------------------------------------------- lobby messages (main thread)
static void coopOn(const json::V& m) {
    std::string op = m["op"].str();
    if (op == "welcome") { g_lobId = (int)m["id"].num(); g_lobKey = m["key"].str(); g_lobUdpIps.clear(); for (auto& x : m["udp"].a) g_lobUdpIps.push_back(x.str()); SAFE("udp", udpSetLobby()); return; }
    if (op == "coop_rooms") { g_co.rooms = m["rooms"]; rselFill(); }
    else if (op == "coop_joined" || op == "coop_room") {
        bool first = !g_co.inRoom; g_co.croom = m["room"]; g_co.inRoom = true;
        if (first) { g_co.ready = false; closeUi(g_co.rsel); closeUi(g_co.create); coopInfo(); coopLoad("UI_CoopRoomMain", (void*)roomLoaded); }
        else roomShow(); }
    else if (op == "coop_left") { g_co.inRoom = false; g_co.croom = json::V(); }
    else if (op == "relay") { auto it = g_peers.find(m["from"].str()); const json::V& d = m["d"]; std::string k = d["k"].str();
        if (it != g_peers.end() && k == "in") it->second.pending.push_back(d["b"].str());   // older builds' records (TCP)
        else if (g_stageNet && k == "so") { SAFE("stage event", runSO(d)); }
        else if (g_stageNet && !g_coHost && k == "sr") { SAFE("enemy update", runReg(d)); }
        else if (g_stageNet && !g_coHost && k == "hp") { SAFE("enemy hp", applyHp(d)); } }
    else if (op == "coop_start") { g_co.croom = m["room"]; g_co.started = true; peersFromRoom(); int st = (int)g_co.croom["stage"].num(); L("online: co-op start, stage %d", st); openGoCheck(st, 1); }
    else if (op == "error") { std::string k = m["msg"].str(); onlineTip(loc(k.c_str())); }
    else if (op == "_down") { if (g_co.inRoom) { g_co.inRoom = false; closeUi(g_co.room); } onlineTip("Lost the connection to the X DiVE Online lobby (" + g_onl["server"].str() + ")."); } }
static void coopFrame() {   // every frame
    std::deque<std::string> in; { std::lock_guard<std::mutex> lk(g_lobMx); in.swap(g_lobIn); }
    for (auto& line : in) { json::V m; if (json::parse(line, m)) SAFE("co-op message", coopOn(m)); }
    SAFE("co-op stage", stageFrame());
    if (g_co.goFrames > 0 && --g_co.goFrames == 0 && live(g_co.goUi)) { L("online: entering the room's stage"); C(g_co.goUi.o, "OnGoBattle"); }
    if (g_co.goUi.o && !live(g_co.goUi)) { g_co.goUi = nullptr; g_co.goFrames = 0; if (g_co.goMode == 2 && g_co.inRoom) coopInfo(); } }   // Battle Preparation closed: show the new loadout to the room

// ---------------------------------------------------------------- buttons on the co-op screens
static int underUi(Obj* btn, const Ref& r) {   // the button sits in that screen
    if (!live(r)) return 0; int want = iid(uiTr(r.o)); for (Obj* t = call0(btn, "get_transform"); t; t = call0(t, "get_parent")) if (iid(t) == want) return 1; return 0; }
static std::string cloneIdx(Obj* btn, const char* prefix, int* idx) {   // the XDCo... clone a button belongs to
    for (Obj* t = call0(btn, "get_transform"); t; t = call0(t, "get_parent")) { std::string n = objName(call0(t, "get_gameObject")); if (n.compare(0, strlen(prefix), prefix) == 0) { *idx = atoi(n.c_str() + strlen(prefix)); return n; } }
    return std::string(); }
static bool coopClick(Obj* btn) {
    Obj* go = call0(btn, "get_gameObject"); std::string name = go ? objName(go) : std::string(); int idx = -1;
    if (underUi(btn, g_co.sel)) {
        if (!cloneIdx(btn, "XDCoopStage_", &idx).empty()) { selPick(idx); return true; }
        if (name == "BtnRoomSelect") { coopLoad("UI_RoomSelect", (void*)rselLoaded); return true; }
        if (name == "BtnCreateRoom") { coopLoad("UI_CreateRoom", (void*)createLoaded); return true; }
        if (name == "BtnCreateSingleRoom") { openGoCheck(g_co.stage, 0); return true; }
        return false; }
    if (underUi(btn, g_co.rsel)) {
        if (!cloneIdx(btn, "XDCoopRoom_", &idx).empty()) { if (idx >= 0 && idx < (int)g_co.rooms.a.size()) lobSend("{\"op\":\"coop_join\",\"id\":" + jq(g_co.rooms.a[idx]["id"].str()) + "}"); return true; }
        if (name == "BtnRefresh") { lobSend("{\"op\":\"coop_list\",\"stage\":" + std::to_string(g_co.stage) + "}"); return true; }
        if (name == "BtnCreateRoom") { coopLoad("UI_CreateRoom", (void*)createLoaded); return true; }
        return false; }
    if (underUi(btn, g_co.create)) {
        if (name == "XDCoopSelStage") { auto& v = g_co.ids; auto it = std::find(v.begin(), v.end(), g_co.pickStage); g_co.pickStage = v.empty() ? 0 : (it == v.end() || ++it == v.end()) ? v[0] : *it; createShow(); return true; }
        if (name == "BtnOK") { createOk(); return true; }
        if (name == "BtnCancel" || name == "ImageR (1)") { closeUi(g_co.create); return true; }
        return name.compare(0, 8, "XDCoopSe") == 0; }
    if (underUi(btn, g_co.room)) {
        if (name == "BtnStart") { lobSend("{\"op\":\"coop_start\"}"); return true; }
        if (name == "BtnStart2") { g_co.ready = !g_co.ready; lobSend(std::string("{\"op\":\"coop_ready\",\"on\":") + (g_co.ready ? "true" : "false") + "}"); roomShow(); return true; }
        if (name == "BtnBattleSetting") { openGoCheck((int)g_co.croom["stage"].num(), 2); return true; }
        if (name == "TabInvite") { roomTab(true); return true; }
        if (name == "TabStageInfo") { roomTab(false); return true; }
        if (!cloneIdx(btn, "XDCoopMember_", &idx).empty()) return true;
        if (name == "Button" || name == "BtnInvite") { onlineTip("Not available in X DiVE Online yet."); return true; }
        return false; }
    return false; }

// a co-op screen closed (its back button, or Back): leaving the room tells the lobby
static void coopClosed(Obj* ui) {
    int id = iid(ui);
    if (live(g_co.room) && iid(g_co.room.o) == id) { L("online: left the co-op room"); g_co.room = nullptr; if (g_co.inRoom) lobSend("{\"op\":\"coop_leave\"}"); g_co.inRoom = false; g_co.ready = false; }
    for (Ref* r : {&g_co.sel, &g_co.rsel, &g_co.create}) if (live(*r) && iid(r->o) == id) *r = nullptr;
    if (live(g_co.goUi) && iid(g_co.goUi.o) == id) { g_co.goUi = nullptr; g_co.goFrames = 0; if (g_co.goMode == 2 && g_co.inRoom) coopInfo(); } }   // a new loadout: show it to the room
static void coopBackHome() {   // the main menu again. After a co-op stage the players go back to their room, as in the online game
    bool back = g_co.inRoom && g_co.started && g_lobState == 2;
    g_stageNet = false; g_peers.clear(); g_prevSend = nullptr; g_co.started = g_co.ready = false;
    g_co.sel = nullptr; g_co.rsel = nullptr; g_co.create = nullptr; g_co.room = nullptr; g_co.goUi = nullptr; g_co.goFrames = 0;
    if (back) { lobSend("{\"op\":\"coop_end\"}"); coopInfo(); L("online: back from the co-op stage, reopening the room"); coopLoad("UI_CoopRoomMain", (void*)roomLoaded); return; }
    if (g_co.inRoom) { lobSend("{\"op\":\"coop_leave\"}"); L("online: back at the menu, co-op room left"); }
    g_co.inRoom = false; g_co.croom = json::V(); }
static void coopOpen() {
    if (g_onl["mode"].str() == "lan") { onlineTip("Co-op rooms use the X DiVE Online lobby.\nLAN / Direct IP co-op comes in a later test build."); return; }
    lobConnect(); coopLoad("UI_CoopStageSelectUI", (void*)selLoaded); }
