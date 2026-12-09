// Online mode (included by xdmod.cpp). The loader's START ONLINE writes xdmods/online.json:
//   {"mode":"online"|"lan","server":"host[:port]","room":"ch1","channel":"CH 1 - Revival X","name":"...","host":bool}
// and adds the "online look" pack (xdmods/_xdonline_ui): the online game's own title screen (ui/ui_title_3), main menu
// (ui/ui_hometop) and title music (bgm_st_crystal), from the original game. Offline's scripts run on those prefabs, but
// the prefabs were made for the online game's versions of TitleNewUI / HometopUI, so here:
//   - the fields only Offline's scripts have get hidden stand-ins before the scripts wake (else they stop on null)
//   - the title's server bar shows the channel and the ID line the player's name
//   - the menu's boards (DiVE, Arena, Equip, Lab, Character, Guild) open and close as in the online game, and every
//     button whose online method Offline lacks is sent to Offline's matching screen (or to Co-op / Arena)
//   - the online labels are Chinese source text (the online game translated them by that text): English is set here
// Without the pack (older loader), the Offline menu gets two cloned buttons instead (Co-op, Arena).
// DiVE > Co-op opens the original co-op screens (coop.inc).
static bool g_onlineOn = false; static json::V g_onl; static std::string g_onlChannel;

static const Method* findSig(Klass* k, const char* n, int argc, const char* p0) {   // a non-generic overload by its first parameter's type
    for (; k; k = il2cpp_class_get_parent(k)) { void* it = nullptr;
        while (const Method* m = il2cpp_class_get_methods(k, &it)) {
            if (strcmp(il2cpp_method_get_name(m), n) || (int)il2cpp_method_get_param_count(m) != argc || il2cpp_method_is_generic(m)) continue;
            if (p0 && argc > 0) { const char* tn = il2cpp_type_get_name(il2cpp_method_get_param(m, 0)); if (!tn || strcmp(tn, p0)) continue; }
            return m; } }
    return nullptr; }
static Obj* typeOf(Klass* k) { return k ? il2cpp_type_get_object(il2cpp_class_get_type(k)) : nullptr; }
static Obj* call0(Obj* o, const char* n) { return o ? call(find(il2cpp_object_get_class(o), n, 0), o, nullptr, n) : nullptr; }
static std::string objName(Obj* o) { return str(call0(o, "get_name")); }
static void setName(Obj* o, const std::string& s) { void* a[1] = {il2cpp_string_new(s.c_str())}; call(find(il2cpp_object_get_class(o), "set_name", 1), o, a, "set_name"); }
static int ival(Obj* o) { return o ? *(int*)il2cpp_object_unbox(o) : 0; }
static bool bval(Obj* o) { return o && *(bool*)il2cpp_object_unbox(o); }
static Obj* getComp(Obj* go, Klass* k) {   // GameObject.GetComponent(Type); some overloads are stripped from this build
    if (!go || !k) return nullptr; void* a[1] = {typeOf(k)}; const Method* m = findSig(il2cpp_object_get_class(go), "GetComponent", 1, "System.Type");
    return m ? call(m, go, a, "GetComponent") : nullptr; }
static void walk(Obj* tr, int depth, const std::function<void(Obj*, int)>& f) {   // a Transform and everything under it
    if (!tr || depth > 14) return; f(tr, depth); int n = ival(call0(tr, "get_childCount")); const Method* gc = find(il2cpp_object_get_class(tr), "GetChild", 1);
    for (int i = 0; i < n; i++) { void* a[1] = {&i}; walk(call(gc, tr, a, "GetChild"), depth + 1, f); } }
static std::vector<Obj*> compsUnder(Obj* go, Klass* k) { std::vector<Obj*> r; walk(call0(go, "get_transform"), 0, [&](Obj* t, int) { if (Obj* c = getComp(call0(t, "get_gameObject"), k)) r.push_back(c); }); return r; }
static void setText(Obj* t, const std::string& s) { if (!t) return; void* a[1] = {il2cpp_string_new(s.c_str())}; call(find(il2cpp_object_get_class(t), "set_text", 1), t, a, "set_text"); }
static Obj* trFind(Obj* tr, const char* path) { if (!tr) return nullptr; void* a[1] = {il2cpp_string_new(path)}; return call(find(il2cpp_object_get_class(tr), "Find", 1), tr, a, "Transform.Find"); }
static Obj* goFind(Obj* comp, const char* path) { Obj* t = trFind(call0(comp, "get_transform"), path); return t ? call0(t, "get_gameObject") : nullptr; }
static void setEnabled(Obj* beh, bool on) { if (!beh) return; void* a[1] = {&on}; call(find(il2cpp_object_get_class(beh), "set_enabled", 1), beh, a, "set_enabled"); }
static Obj* newGO(const char* name, Obj* parentTr) {   // a hidden GameObject under parentTr (destroyed with it)
    Klass* gk = clsNs("UnityEngine", "GameObject"); Obj* go = il2cpp_object_new(gk); void* a[1] = {il2cpp_string_new(name)};
    call(find(gk, ".ctor", 1), go, a, "GameObject.ctor"); setActive(go, false);
    if (parentTr) { Obj* tr = call0(go, "get_transform"); bool wps = false; void* pa[2] = {parentTr, &wps}; call(findSig(il2cpp_object_get_class(tr), "SetParent", 2, "UnityEngine.Transform"), tr, pa, "SetParent"); }
    return go; }
static Obj* addComp(Obj* go, Klass* k) { void* a[1] = {typeOf(k)}; return call(findSig(il2cpp_object_get_class(go), "AddComponent", 1, "System.Type"), go, a, "AddComponent"); }
static void fset(Obj* o, const char* n, Obj* v) { void* f = ffind(il2cpp_object_get_class(o), n); if (f) il2cpp_field_set_value(o, f, v); }
static Obj* fgetq(Obj* o, const char* n) { void* f = o ? ffind(il2cpp_object_get_class(o), n) : nullptr; Obj* v = nullptr; if (f) il2cpp_field_get_value(o, f, &v); return v; }   // no log when missing
static int fint(Obj* o, const char* n) { void* f = o ? ffind(il2cpp_object_get_class(o), n) : nullptr; int v = 0; if (f) il2cpp_field_get_value(o, f, &v); return v; }

// a Button's first persistent onClick call: method name and target (the prefab's wiring, made for the online scripts)
static std::string clickMethod(Obj* btn, Obj** target) {
    if (target) *target = nullptr; Obj* ev = fgetq(btn, "m_OnClick"); Obj* grp = fgetq(ev, "m_PersistentCalls"); Obj* lst = fgetq(grp, "m_Calls");
    Obj* items = fgetq(lst, "_items"); if (!items || fint(lst, "_size") < 1) return std::string();
    Obj* pc = *(Obj**)((char*)items + 0x20); if (!pc) return std::string();
    if (target) *target = fgetq(pc, "m_Target"); return str(fgetq(pc, "m_MethodName")); }

// labels of the online prefabs (their source text) as the online game showed them in English. 挑戰關卡 stays: the
// online game never translated it either.
static const char* g_labels[][2] = {
    {"公告", "Notice"}, {"排行榜", "Ranking"}, {"好友", "Friend"}, {"圖鑑", "Gallery"}, {"幸運轉盤", "Lucky\nRoulette"}, {"當期活動", "Event"},
    {"出擊", "DiVE"}, {"裝備", "Equip"}, {"競技", "Arena"}, {"研究室", "Lab"}, {"膠囊", "Capsule"}, {"任務", "Mission"}, {"角色", "Character"}, {"公會", "Guild"},
    {"劇情關卡", "Story"}, {"活動關卡", "Event"}, {"共鬥關卡", "Co-op"}, {"挑戰關卡", "Challenge"}, {"武器", "Weapon"}, {"防具/道具", "Repository"}, {"晶片", "Chip"},
    {"對戰模式", "Battle Mode"}, {"排位賽", "Ranked Match"}, {"道具研究", "Items"}, {"技能研究", "Skills"}, {"後備研究", "Backup"}, {"卡片", "Card"},
    {"總戰力", "Total Power"}, {"加入公會", "Join Guild"}, {"創立公會", "Create Guild"}, {"公會邀請", "Guild Invites"}, {"加倍活動中!", "Bonus Event!"}, {"掉落活動", "Drop Event"},
    {"-點擊畫面開始遊戲-", "Start Game"}, {"選單", "Menu"}};
static void translate(Obj* root) {
    Klass* tk = clsNs("UnityEngine.UI", "Text"); int n = 0;
    for (Obj* t : compsUnder(call0(root, "get_gameObject"), tk)) { std::string s = str(call0(t, "get_text"));
        for (auto& l : g_labels) if (s == l[0]) { if (void* f = ffind(il2cpp_object_get_class(t), "IsLocalizationText")) { bool no = false; il2cpp_field_set_value(t, f, &no); } setText(t, l[1]); n++; break; } }
    L("online: %d labels set", n); }

// Offline-only fields of a script, given hidden stand-ins so Offline's code has something to switch on and off
static void standIns(Obj* self, std::initializer_list<const char*> goFields, Klass* withComp = nullptr) {
    Obj* tr = call0(self, "get_transform");
    for (const char* n : goFields) { if (!ffind(il2cpp_object_get_class(self), n) || fgetq(self, n)) continue;
        Obj* go = newGO((std::string("XDOnline_") + n).c_str(), tr); Obj* v = withComp ? addComp(go, withComp) : go; fset(self, n, v); } }

// ---------------------------------------------------------------- messages
static void onlineTip(const std::string& s) { L("online: tip: %s", s.c_str()); Obj* gm = single("OrangeGameManager");   /* its _instance is on the generic base, so ask get_Instance */ float d = 2.0f;   /* seconds on screen */ void* a[2] = {il2cpp_string_new(s.c_str()), &d};
    if (gm) call(findSig(il2cpp_object_get_class(gm), "ShowTipDialog", 2, "System.String"), gm, a, "ShowTipDialog"); }
#include "coop.inc"   // the co-op screens and the lobby's co-op rooms
static void onlineClick(const std::string& which) {
    L("online: %s pressed", which.c_str());
    if (which == "XDOnline_Coop") coopOpen();
    else onlineTip("ARENA  (" + g_onlChannel + ")\nPvP and Ranked PvP are coming in a later test build."); }

// ---------------------------------------------------------------- title screen
static bool isOnlineTitle(Obj* ui) { return trFind(call0(ui, "get_transform"), "btnZoneB") != nullptr; }
static void (*o_TitleAwake)(Obj*, const Method*);
static void h_TitleAwake(Obj* self, const Method* m) {
    if (g_onlineOn && isOnlineTitle(self)) standIns(self, {"btnExitGame"}, clsNs("UnityEngine.UI", "Button"));
    o_TitleAwake(self, m); }
static void (*o_TitleSetup)(Obj*, const Method*);
static void h_TitleSetup(Obj* self, const Method* m) {
    o_TitleSetup(self, m); if (!g_onlineOn) return;
    if (isOnlineTitle(self)) {   // the online title: channel in the server bar, player name on the ID line
        Klass* tk = clsNs("UnityEngine.UI", "Text");
        setText(getComp(goFind(self, "btnZoneB/textZone"), tk), g_onlChannel);
        setText(getComp(goFind(self, "BtnSubMenu/textPlayerId"), tk), "ID:" + g_onl["name"].str());
        setActive(goFind(self, "btnZoneB/textZone/serverIconGreen"), true); setActive(goFind(self, "btnZoneB/textZone/serverIconRed"), false); setActive(goFind(self, "btnZoneB/textZone/serverIconGrey"), false);
        translate(self); L("online: online title, %s", g_onlChannel.c_str()); return; }
    Obj* t = fget(self, "textVersion"); if (!t) { L("online: title has no version text"); return; }   // no online pack: Offline's title, channel beside the version
    std::string s = str(call0(t, "get_text")) + "      X DiVE Online:  " + g_onlChannel;
    setText(t, s); int ov = 1; void* a[1] = {&ov}; call(find(il2cpp_object_get_class(t), "set_horizontalOverflow", 1), t, a, "hOverflow");
    L("online: title shows %s", g_onlChannel.c_str()); }

// title music: the online title's theme, the X DiVE arrangement of Crystal Snail's stage (bgm_st_crystal, BGM02 cue 3,
// also in Offline's own banks). The online game set it from server data; its BGM00 cue 1 is Offline's title theme.
// Until the bank is loaded the title stays quiet, then onlineTick starts it.
static const char* kOnlineBgm = "BGM02"; static const int kOnlineBgmCue = 3;
static int g_bgmPending; static void (*o_PlayBGM)(Obj*, Obj*, int, const Method*);
static bool bankReady(Obj* am, bool request) {
    Klass* k = il2cpp_object_get_class(am); void* ea[1] = {il2cpp_string_new(kOnlineBgm)};
    if (bval(call(find(k, "IsAtomSourceExist", 1), am, ea, "IsAtomSourceExist"))) return true;
    if (request) { void* pa[2] = {il2cpp_string_new(kOnlineBgm), nullptr}; call(findSig(k, "PreloadAtomSource", 2, "System.String"), am, pa, "PreloadAtomSource"); L("online: loading the online title music"); }
    return false; }
static void h_PlayBGM(Obj* self, Obj* acb, int cue, const Method* m) {
    if (g_onlineOn && cue == 1 && str(acb) == "BGM00") {
        if (bankReady(self, true)) { g_bgmPending = 0; o_PlayBGM(self, il2cpp_string_new(kOnlineBgm), kOnlineBgmCue, m); L("online: online title music (%s cue %d)", kOnlineBgm, kOnlineBgmCue); return; }
        g_bgmPending = 1; return; }
    if (g_bgmPending) g_bgmPending = 0;   // another tune was asked for meanwhile: that one wins
    o_PlayBGM(self, acb, cue, m); }

// ---------------------------------------------------------------- main menu
static const char* kBoards[] = {"Group_Main", "Group_Pve", "Group_Equip", "Group_Pvp", "Group_Lab", "Group_Character", "Group_Guild"};
static bool isOnlineHome(Obj* ui) { return trFind(call0(ui, "get_transform"), "BoardUI/Group_Main") != nullptr; }
static int g_board;   // index in kBoards shown now
static void showBoard(Obj* home, int b) {
    Klass* ck = clsNs("UnityEngine", "Canvas");
    for (int i = 0; i < 7; i++) setEnabled(getComp(goFind(home, (std::string("BoardUI/") + kBoards[i]).c_str()), ck), i == b);
    g_board = b; }
static void homeSE(Obj* home, const char* field) { int se = fint(home, field); void* a[1] = {&se}; call(find(il2cpp_object_get_class(home), "OnClickSystemSE", 1), home, a, "OnClickSystemSE"); }
static void (*o_HomeAwake)(Obj*, const Method*);
static void h_HomeAwake(Obj* self, const Method* m) {
    if (g_onlineOn && isOnlineHome(self)) {
        standIns(self, {"_groupFight", "_groupPrepare", "_imgEvent", "_imgChip", "_imgFS"});
        if (void* f = ffind(il2cpp_object_get_class(self), "_orangeTexts")) { Obj* cur = nullptr; il2cpp_field_get_value(self, f, &cur);
            if (!cur) { Obj* arr = il2cpp_array_new(cls("OrangeText"), 0); il2cpp_field_set_value(self, f, arr); } }
        L("online: online main menu"); }
    o_HomeAwake(self, m); }

static void addOnlineButtons(Obj* home) {   // without the pack: Co-op and Arena cloned into Offline's DiVE panel
    Obj* grp = fget(home, "_groupFight"); if (!grp) { L("online: menu has no _groupFight"); return; }
    Klass* bk = clsNs("UnityEngine.UI", "Button"); Klass* tk = clsNs("UnityEngine.UI", "Text"); Klass* ok = clsNs("UnityEngine", "Object");
    std::vector<Obj*> btns = compsUnder(grp, bk); if (btns.empty()) { L("online: no buttons in _groupFight"); return; }
    Obj* srcs[2] = {nullptr, nullptr};
    for (Obj* b : btns) { Obj* go = call0(b, "get_gameObject"); std::string nm = objName(go);
        if (nm.compare(0, 9, "XDOnline_") == 0) return;
        if (nm == "BtnStory") srcs[0] = go; if (nm == "BtnEvent") srcs[1] = go; }
    if (!srcs[0]) srcs[0] = call0(btns[0], "get_gameObject"); if (!srcs[1]) srcs[1] = srcs[0];
    const Method* inst = findSig(ok, "Instantiate", 1, "UnityEngine.Object");
    const char* names[2] = {"XDOnline_Coop", "XDOnline_Arena"}; const char* labels[2] = {"Co-op", "Arena"};
    for (int k = 0; k < 2; k++) { Obj* src = srcs[k]; Obj* srcTr = call0(src, "get_transform"); Obj* parent = call0(srcTr, "get_parent");
        void* a[1] = {src}; Obj* go = call(inst, nullptr, a, "Instantiate"); if (!go) return; setName(go, names[k]);
        for (Obj* te : compsUnder(go, tk)) { if (void* f = ffind(il2cpp_object_get_class(te), "IsLocalizationText")) { bool no = false; il2cpp_field_set_value(te, f, &no); } setText(te, labels[k]); }
        Obj* tr = call0(go, "get_transform"); bool wps = false; void* pa[2] = {parent, &wps}; call(findSig(il2cpp_object_get_class(tr), "SetParent", 2, "UnityEngine.Transform"), tr, pa, "SetParent");
        Obj* pos = call0(srcTr, "get_anchoredPosition"); Obj* size = call0(srcTr, "get_sizeDelta");
        if (pos && size) { float* p = (float*)il2cpp_object_unbox(pos); float* sz = (float*)il2cpp_object_unbox(size); float v[2] = {p[0], p[1] + sz[1] + 12};
            void* va[1] = {v}; call(find(il2cpp_object_get_class(tr), "set_anchoredPosition", 1), tr, va, "set_anchoredPosition"); }
        Obj* sc = call0(srcTr, "get_localScale"); if (sc) { void* la[1] = {il2cpp_object_unbox(sc)}; call(find(il2cpp_object_get_class(tr), "set_localScale", 1), tr, la, "set_localScale"); }
        L("online: added %s (copy of %s)", labels[k], objName(src).c_str()); } }

static void setupOnlineHome(Obj* home) {
    showBoard(home, 0);
    setActive(goFind(home, "BoardUI/Group_Main/BtnGhara"), false); setActive(goFind(home, "BoardUI/Group_Main/BtnQuest"), false);   // the online game's newer board row: Capsule, Mission, Guild
    setActive(goFind(home, "BanedUI"), false);   // the online game's ban notice (its script, missing in Offline, hid it)
    Klass* tk = clsNs("UnityEngine.UI", "Text");   // stamina: Offline never spends it, so always full, as limit/limit like the original showed
    Obj* ph = single("PlayerHelper"); int lim = ph ? C<int>(ph, "GetStaminaLimit") : 0; if (lim <= 0) lim = 180;
    setText(getComp(goFind(home, "TopUI/Energy/TextEnergy"), tk), std::to_string(lim) + "/" + std::to_string(lim)); setText(getComp(goFind(home, "TopUI/Energy/TextTime"), tk), "");
    if (Obj* fg = getComp(goFind(home, "TopUI/Energy/ProgressBg/ProgressFg"), clsNs("UnityEngine.UI", "Image"))) { float one = 1.f; void* a[1] = {&one}; call(find(il2cpp_object_get_class(fg), "set_fillAmount", 1), fg, a, "set_fillAmount"); }
    translate(home); }
static void (*o_HomeSetup)(Obj*, Obj*, bool, const Method*);
static void h_HomeSetup(Obj* self, Obj* c, bool day, const Method* m) {
    o_HomeSetup(self, c, day, m); if (!g_onlineOn) return;
    coopBackHome();
    if (isOnlineHome(self)) setupOnlineHome(self); else addOnlineButtons(self); }
static void (*o_HomeEscape)(Obj*, const Method*);
static void h_HomeEscape(Obj* self, const Method* m) {   // Back closes an open board first, as in the online game
    if (g_onlineOn && g_board && isOnlineHome(self)) { homeSE(self, "m_clickSub"); showBoard(self, 0); return; }
    o_HomeEscape(self, m); }

// the online menu's buttons. Methods Offline's HometopUI also has (OnClickPowerBtn...) run as wired.
static const char* g_homeMap[][2] = {
    {"OnClick_PVE_BtnStory", "OnClickStory"}, {"OnClick_PVE_BtnEvent", "OnClickEvent"}, {"OnClick_PVE_BtnChallenge", "OnClickChallenge"},
    {"OnClick_Equip_BtnWeaponUI", "OnClickWeapon"}, {"OnClick_Equip_BtnArmorUI", "OnClickBagAndArmor"}, {"OnClick_Equip_BtnChipUI", "OnClickChip"},
    {"OnClick_LAB_BtnSkill", "OnClickFSSkill"}, {"OnClickMenuCharacterBtn", "OnClickCharacter"}, {"OnClickMenuCardBtn", "OnClickCard"},
    {"OnClickQuestBtn", "OnClickQuest"}, {"OnClickShopBtn", "OnClickShop"}, {"OnClickSettingBtn", "OnClickSetting"}, {"OnClickIllustrationBtn", "OnClickGallery"}};
static Obj* homeOf(Obj* btn) {   // the HometopUI the button sits in
    Klass* hk = cls("HometopUI"); for (Obj* t = call0(btn, "get_transform"); t; t = call0(t, "get_parent")) if (Obj* h = getComp(call0(t, "get_gameObject"), hk)) return h; return nullptr; }
static bool homeClick(Obj* btn, const std::string& mth) {
    Obj* home = homeOf(btn); if (!home || !isOnlineHome(home)) return false;
    static const std::pair<const char*, int> boards[] = {{"OnClickBoard_To_Pve", 1}, {"OnClickBoard_To_Equip", 2}, {"OnClickBoard_To_Pvp", 3}, {"OnClickBoard_To_Lab", 4}, {"OnClickBoard_To_Character", 5}, {"OnClickGuildBtn", 6}, {"OnClickClose_SubBoard", 0}, {"OnClickBoard_To_Main", 0}};
    for (auto& b : boards) if (mth == b.first) { homeSE(home, b.second ? "m_clickBoard" : "m_clickSub"); showBoard(home, b.second); L("online: board %s", kBoards[b.second]); return true; }
    for (auto& e : g_homeMap) if (mth == e[0]) { L("online: %s -> %s", e[0], e[1]); call0(home, e[1]); return true; }
    if (mth == "OnClick_PVE_BtnMultiplay") { onlineClick("XDOnline_Coop"); return true; }
    if (mth == "OnClick_PVP_BtnPvpMain" || mth == "OnClick_PVP_BtnPvpRank") { onlineClick("XDOnline_Arena"); return true; }
    if (mth == "OnClickBtnLeft") { Obj* g = goFind(home, "LeftUI/leftBtnGroup"); bool on = g && bval(call0(g, "get_activeSelf")); setActive(g, !on); homeSE(home, "m_clickSub"); return true; }
    if (find(il2cpp_object_get_class(home), mth.c_str(), 0)) return false;   // Offline has it: as wired
    homeSE(home, "m_clickSub"); onlineTip("Not available in X DiVE Online yet."); L("online: %s not available", mth.c_str()); return true; }

static void (*o_BtnPress)(Obj*, const Method*);
static void h_BtnPress(Obj* self, const Method* m) {
    if (g_onlineOn && self) {
        bool done = false; SAFE("co-op button", done = coopClick(self)); if (done) return;
        Obj* go = call0(self, "get_gameObject"); std::string name = go ? objName(go) : std::string();
        if (name.compare(0, 9, "XDOnline_") == 0) { onlineClick(name); return; }
        Obj* tgt = nullptr; std::string mth = clickMethod(self, &tgt); Klass* tc = tgt ? il2cpp_object_get_class(tgt) : nullptr; std::string tn = tc ? il2cpp_class_get_name(tc) : "";
        if (tn == "HometopUI" || (mth.size() && !tgt && homeOf(self))) { if (homeClick(self, mth.empty() ? name : mth)) return; }
        else if (tn == "TitleNewUI" && !find(tc, mth.c_str(), 0)) {   // the online title's server bar and Menu button
            L("online: title %s", mth.c_str()); if (mth == "OnClickZoneSelectUI") onlineTip("Channel: " + g_onlChannel + "\nChange channel in the mod loader's Online page."); return; }
    }
    o_BtnPress(self, m); }

static void (*o_UIClose)(Obj*, const Method*);
static void h_UIClose(Obj* self, const Method* m) { if (g_onlineOn && self) SAFE("co-op close", coopClosed(self)); o_UIClose(self, m); }

// ---------------------------------------------------------------- per frame (main thread)
// The mod can load after the game has already put Offline's title on screen (first start after an update: the loader
// reads the game's shaders first, and the game gets ahead). Then the title is reloaded once, as the game does itself
// after its idle time, so the online title replaces it.
static bool g_titleFixDone = false; static float g_titleFixNext = 0;
static void titleFix() {
    float t = now(); if (t < g_titleFixNext) return; g_titleFixNext = t + 0.5f;
    Obj* osm = single("OrangeSceneManager"); if (!osm) return; std::string sc = str(C(osm, "get_NowScene"));
    if (sc == "hometop" || sc == "StageTest" || sc == "WorldView") { g_titleFixDone = true; return; }   // past the title
    if (sc != "title" || C<bool>(osm, "get_IsLoading")) return;
    void* a[1] = {typeOf(cls("TitleNewUI"))}; Obj* ui = call(findSig(clsNs("UnityEngine", "Object"), "FindObjectOfType", 1, "System.Type"), nullptr, a, "FindObjectOfType");
    if (!ui) return; g_titleFixDone = true; if (isOnlineTitle(ui)) return;
    L("online: Offline's title was already up when the mod loaded; reopening the title");
    C(osm, "ChangeScene", il2cpp_string_new("title"), 0, (Obj*)nullptr, true, false); }
static void onlineFrame() { coopFrame(); if (!g_titleFixDone) SAFE("title", titleFix()); }   // every frame
static void onlineTick() {
    if (g_bgmPending && g_bgmPending++ < 40) { Obj* am = singleton("AudioManager");   // ~20 s at one check per 30 frames
        if (am && bankReady(am, false)) { g_bgmPending = 0; Obj* acb = il2cpp_string_new("BGM00"); h_PlayBGM(am, acb, 1, nullptr); } }
    else g_bgmPending = 0; }

// ---- stage-load traces (online sessions): where a co-op stage load stops
static std::string objStr(Obj* o) { if (!o) return "null"; Obj* s = call0(o, "ToString"); return s ? str(s) : "?"; }
static Obj* (*o_LoadStage)(Obj*, Obj*, Obj*, const Method*);
static Obj* h_LoadStage(Obj* upd, Obj* path, Obj* assets, const Method* m) {
    L("online: LoadStage %s", path ? str(path).c_str() : "null"); Obj* r = o_LoadStage(upd, path, assets, m);
    L("online: LoadStage done, %d parts", r ? count(r) : -1); return r; }
static Obj* (*o_LoadPer)(Obj*, Obj*, const Method*);
static Obj* h_LoadPer(Obj* jstr, Obj* upd, const Method* m) {
    Obj* r = o_LoadPer(jstr, upd, m); L("online: stage part %d chars -> %s", jstr ? (int)str(jstr).size() : -1, r ? "ok" : "null"); return r; }
static void (*o_ULog)(int, int, Obj*, Obj*, const Method*);
static void h_ULog(int lv, int opt, Obj* msg, Obj* ctx, const Method* m) { if (lv != 3) L("unity %d: %s", lv, msg ? str(msg).substr(0, 400).c_str() : ""); o_ULog(lv, opt, msg, ctx, m); }
static void (*o_UExc)(Obj*, Obj*, const Method*);
static void h_UExc(Obj* ex, Obj* ctx, const Method* m) { L("unity exception: %s", objStr(ex).substr(0, 600).c_str()); o_UExc(ex, ctx, m); }

static void onlineInit() {
    std::string js; if (!slurp(std::string(ROOT) + "/online.json", js) || !json::parse(js, g_onl)) { L("online: off"); return; }
    g_onlineOn = true; g_logLoads = true; g_onlChannel = g_onl["channel"].str(); L("online: %s room %s on %s as %s", g_onl["mode"].str().c_str(), g_onlChannel.c_str(), g_onl["server"].str().c_str(), g_onl["name"].str().c_str());
    auto hk = [](const Method* mt, const char* n, void* r, void** o) { if (!mt || !hook(*(void**)mt, r, o, n)) L("online: could not hook %s", n); };
    Klass* tu = cls("TitleNewUI"); Klass* hu = cls("HometopUI");
    hk(find(tu, "Awake", 0), "TitleNewUI.Awake", (void*)h_TitleAwake, (void**)&o_TitleAwake);
    hk(find(tu, "Setup", 0), "TitleNewUI.Setup", (void*)h_TitleSetup, (void**)&o_TitleSetup);
    hk(find(hu, "Awake", 0), "HometopUI.Awake", (void*)h_HomeAwake, (void**)&o_HomeAwake);
    hk(find(hu, "Setup", 2), "HometopUI.Setup", (void*)h_HomeSetup, (void**)&o_HomeSetup);
    hk(find(hu, "DoCustomEscapeEvent", 0), "HometopUI.DoCustomEscapeEvent", (void*)h_HomeEscape, (void**)&o_HomeEscape);
    hk(find(clsNs("UnityEngine.UI", "Button"), "Press", 0), "Button.Press", (void*)h_BtnPress, (void**)&o_BtnPress);
    hk(find(cls("OrangeUIBase"), "OnClickCloseBtn", 0), "OrangeUIBase.OnClickCloseBtn", (void*)h_UIClose, (void**)&o_UIClose);
    hk(find(cls("OrangeConsoleCharacter"), "LogicNetworkUpdate", 0), "OrangeConsoleCharacter.LogicNetworkUpdate", (void*)h_NetUpd, (void**)&o_NetUpd);
    Klass* ak = cls("AudioManager"); hk(ak ? findSig(ak, "PlayBGM", 2, "System.String") : nullptr, "AudioManager.PlayBGM", (void*)h_PlayBGM, (void**)&o_PlayBGM);
    Klass* su = clsNs("StageLib", "StageUpdate");
    hk(su ? find(su, "LoadStage", 3) : nullptr, "StageUpdate.LoadStage", (void*)h_LoadStage, (void**)&o_LoadStage);
    hk(su ? find(su, "LoadPerStageData", 2) : nullptr, "StageUpdate.LoadPerStageData", (void*)h_LoadPer, (void**)&o_LoadPer);
    hk(find(cls("OrangeCharacter"), "CreateBulletDetail", 1), "OrangeCharacter.CreateBulletDetail", (void*)h_CBD, (void**)&o_CBD);
    hk(find(cls("EnemyControllerBase"), "BaseHurt", 1), "EnemyControllerBase.BaseHurt", (void*)h_BaseHurt, (void**)&o_BaseHurt);
    hk(find(cls("EnemyControllerBase"), "CheckHost", 0), "EnemyControllerBase.CheckHost", (void*)h_CheckHost, (void**)&o_CheckHost);
    hk(su ? find(su, "RegisterSendAndRun", 4) : nullptr, "StageUpdate.RegisterSendAndRun", (void*)h_RegSR, (void**)&o_RegSR);
    hk(su ? find(su, "RegisterSyncBulletSendAndRun", 4) : nullptr, "StageUpdate.RegisterSyncBulletSendAndRun", (void*)h_RegBullet, (void**)&o_RegBullet);
    hk(su ? findSig(su, "SyncStageObj", 5, "System.String") : nullptr, "StageUpdate.SyncStageObj", (void*)h_SyncSO, (void**)&o_SyncSO);   // an empty 4-byte function: the hook only replaces its one instruction
    Klass* dh = clsNs("UnityEngine", "DebugLogHandler");
    hk(dh ? find(dh, "Internal_Log", 4) : nullptr, "DebugLogHandler.Internal_Log", (void*)h_ULog, (void**)&o_ULog);
    hk(dh ? find(dh, "Internal_LogException", 2) : nullptr, "DebugLogHandler.Internal_LogException", (void*)h_UExc, (void**)&o_UExc); }
