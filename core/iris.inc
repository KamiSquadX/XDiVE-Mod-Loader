// Zinogre Iris (character 102): moves ported from MonHunCollabRestored's CH107_Controller onto CH133_Controller.
// The donor class keeps its own behaviour for its real character; only Iris instances are redirected.
struct V3 { float x, y, z; }; struct Q4 { float x, y, z, w; };
struct IrisState { int skillEvent = 0, end = 0, endBreak = 0; bool fired = false, ready = false; uint32_t fx = 0; };
static std::map<Obj*, IrisState> g_iris; static int g_irisId = 102; static Klass* g_donor;
static bool g_pending;
static int SKILL, SKILL0, SKILL0_1, SKILL1, SKILL1_1, ANI0;
static const Method* pick(Klass* k, const char* n, int argc, int idx, const char* type) {
    for (; k; k = il2cpp_class_get_parent(k)) { void* it = nullptr;
        while (auto m = il2cpp_class_get_methods(k, &it)) if (!strcmp(il2cpp_method_get_name(m), n) && (int)il2cpp_method_get_param_count(m) == argc && strstr(il2cpp_type_get_name(il2cpp_method_get_param(m, idx)), type)) return m; }
    return nullptr;
}
static Klass* nested(const char* outer, const char* name) { Klass* o = cls(outer); void* it = nullptr; while (o) { Klass* k = il2cpp_class_get_nested_types(o, &it); if (!k) return nullptr; if (!strcmp(il2cpp_class_get_name(k), name)) return k; } return nullptr; }
static int enumv(Klass* k, const char* n) { void* f = k ? il2cpp_class_get_field_from_name(k, n) : nullptr; int64_t v = 0; if (!f) { L("iris: enum %s missing", n); return -1; } il2cpp_field_static_get_value(f, &v); return (int)v; }
static Klass* ucls(const char* ns, const char* name) { size_t n; auto as = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &n); for (size_t i = 0; i < n; i++) if (auto k = il2cpp_class_from_name(il2cpp_assembly_get_image(as[i]), ns, name)) return k; return nullptr; }
static Obj* ref(Obj* self) { return fget(self, "_refEntity"); }
static int charId(Obj* e) { void* f = ffind(il2cpp_object_get_class(e), "CharacterID"); int v = -1; if (f) il2cpp_field_get_value(e, f, &v); return v; }
static bool mine(Obj* self) { Obj* e = ref(self); return e && charId(e) == g_irisId; }
static Obj* C(Obj* o, const char* n) { return call(find(il2cpp_object_get_class(o), n, 0), o, nullptr, n); }
static int I(Obj* b) { return b ? *(int*)il2cpp_object_unbox(b) : 0; }
static Obj* C1(Obj* o, const char* n, int64_t v) { void* a[1] = {&v}; return call(find(il2cpp_object_get_class(o), n, 1), o, a, n); }
static Obj* inst(const char* c) { return call(find(cls(c), "get_Instance", 0), nullptr, nullptr, c); }
static int sint(const char* c, const char* f) { void* p = ffind(cls(c), f); int v = 0; if (p) il2cpp_field_static_get_value(p, &v); return v; }
static int frames(float s) { void* p = ffind(cls("GameLogicUpdateManager"), "m_fFrameLen"); float l = 0; if (p) il2cpp_field_static_get_value(p, &l); return l > 0 ? (int)(s / l) : 1; }
static Obj** items0(Obj* arr) { return (Obj**)((char*)arr + 0x20); }
static void fx(const char* name, Obj* e) {
    static const Method* m = nullptr; // FxManager.Play<FxBase>(string, Transform, Quaternion, object[])
    if (!m) { const Method* g = pick(cls("FxManager"), "Play", 4, 1, "Transform"); Obj* ro = g ? il2cpp_method_get_object(g, cls("FxManager")) : nullptr; if (!ro) return;
        Obj* ta = il2cpp_array_new(ucls("System", "Type"), 1); il2cpp_gc_wbarrier_set_field(ta, (void**)&items0(ta)[0], il2cpp_type_get_object(il2cpp_class_get_type(cls("FxBase")))); void* a0[1] = {ta};
        Obj* gm = call(find(il2cpp_object_get_class(ro), "MakeGenericMethod", 1), ro, a0, "MakeGeneric"); m = gm ? il2cpp_method_get_from_reflection(gm) : nullptr; L("iris: effect function %s", m ? "ready" : "unavailable"); if (!m) return; }
    Q4 q = {0, 0, 0, 1}; Obj* arr = il2cpp_array_new(ucls("System", "Object"), 0);
    void* a[4] = {il2cpp_string_new(name), fget(e, "ModelTransform"), &q, arr}; Obj* mgr = inst("FxManager"); if (mgr) call(m, mgr, a, name);
}
static Obj* point(Obj* self, const char* name, V3 p) {
    Klass* gk = ucls("UnityEngine", "GameObject"); Obj* g = il2cpp_object_new(gk); void* a[1] = {il2cpp_string_new(name)}; call(pick(gk, ".ctor", 1, 0, "String"), g, a, "GameObject");
    Obj* t = C(g, "get_transform"); Obj* pt = C(self, "get_transform"); void* sp[1] = {pt}; call(pick(il2cpp_object_get_class(t), "SetParent", 1, 0, "Transform"), t, sp, "SetParent"); void* lp[1] = {&p}; call(find(il2cpp_object_get_class(t), "set_localPosition", 1), t, lp, "localPosition"); return t;
}
static Obj** items(Obj* arr) { return (Obj**)((char*)arr + 0x20); }
static int alen(Obj* arr) { return arr ? (int)*(uintptr_t*)((char*)arr + 0x18) : 0; }
static IrisState& st8(Obj* self) {
    IrisState& s = g_iris[self]; if (s.ready) return s; s.ready = true; Obj* e = ref(self);
    Obj* arr = il2cpp_array_new(ucls("UnityEngine", "Transform"), 2); Obj* p0 = point(self, "CustomShootPoint0", {0, 2.1f, 0}); Obj* p1 = point(self, "CustomShootPoint1", {1.5f, 0, 0});
    il2cpp_gc_wbarrier_set_field(arr, (void**)&items(arr)[0], p0); il2cpp_gc_wbarrier_set_field(arr, (void**)&items(arr)[1], p1);
    void* f = ffind(il2cpp_object_get_class(e), "ExtraTransforms"); il2cpp_field_set_value(e, f, arr);
    Obj* mgr = inst("FxManager"); auto pre = find(cls("FxManager"), "PreloadFx", 3); int one = 1;
    for (const char* n : {"fxdemo_zinogre_003", "fxdemo_zinogre_004", "fxdemo_zinogre_005", "fxduring_zinogre_000", "fxduring_zinogre_001", "fxuse_lightbowgun_001"}) { void* a[3] = {il2cpp_string_new(n), &one, nullptr}; if (mgr) call(pre, mgr, a, n); }
    L("iris: set up"); return s;
}
static int reload(Obj* e) { Obj* w = C(e, "GetCurrentSkillObj"); int v = 0; if (w) { void* f = ffind(il2cpp_object_get_class(w), "Reload_index"); il2cpp_field_get_value(w, f, &v); } return v; }
static void shoot(Obj* e, int which) {
    static const Method* m = find(cls("CharacterControlHelper"), "PushBulletSkl", 6); Obj* ex = fget(e, "ExtraTransforms"); int64_t mag = 1; int r = reload(e); int8_t z = 0; bool t = true;
    if (alen(ex) < 2) return; void* a[6] = {e, items(ex)[which], &mag, &r, &z, &t}; call(m, inst("CharacterControlHelper"), a, "PushBulletSkl");
}
static void weapon(Obj* e) { C(e, "EnableCurrentWeapon"); }
static void setb(Obj* e, const char* n, bool b) { void* a[1] = {&b}; call(find(il2cpp_object_get_class(e), n, 1), e, a, n); }
static void status(Obj* e, int64_t m, int64_t s) { void* a[2] = {&m, &s}; call(pick(il2cpp_object_get_class(e), "SetStatus", 2, 0, "MainStatus"), e, a, "SetStatus"); }
static bool held(Obj* e, int64_t b) { void* a[2] = {C(e, "get_UserID"), &b}; Obj* r = call(find(cls("InputStorage"), "IsHeld", 2), inst("InputStorage"), a, "IsHeld"); return r && *(bool*)il2cpp_object_unbox(r); }

static void (*o_press)(Obj*, int, const Method*); static void (*o_release)(Obj*, int, const Method*); static void (*o_check)(Obj*, const Method*); static void (*o_clear)(Obj*, const Method*);
static void (*o_stun)(Obj*, bool, const Method*); static void (*o_start)(Obj*, const Method*); static void (*o_over)(Obj*, const Method*); static Obj* (*o_anim)(Obj*, const Method*);
static void h_press(Obj* self, int id, const Method* m) {
    if (!mine(self)) return o_press(self, id, m);
    Obj* e = ref(self); if ((id != 0 && id != 1) || I(C(e, "get_CurrentActiveSkill")) != -1) return;
    bool tr = true; void* ka[2] = {&id, &tr}; Obj* ok = call(find(il2cpp_object_get_class(e), "CheckUseSkillKeyTrigger", 2), e, ka, "KeyTrigger"); if (!ok || !*(bool*)il2cpp_object_unbox(ok)) return;
    IrisState& s = st8(self); C1(e, "set_CurrentActiveSkill", id); Obj* hl = inst("CharacterControlHelper"); Klass* hk = cls("CharacterControlHelper");
    void* ta[1] = {e}; call(find(hk, "TurnToAimTarget", 1), hl, ta, "TurnToAimTarget");
    Obj* ex = fget(e, "ExtraTransforms"); int r = reload(e);
    if (id == 1 && alen(ex) > 1) { V3 p = {1.5f * (float)I(C(e, "get_direction")), 0, 0}; void* a[1] = {&p}; call(find(il2cpp_object_get_class(items(ex)[1]), "set_localPosition", 1), items(ex)[1], a, "offset"); }
    if (id == 0) fx("fxuse_lightbowgun_001", e);
    { static const Method* vo = pick(cls("CharacterControlBase"), "PlayVoiceSE", 1, 0, "String"); static const Method* sk = pick(cls("CharacterControlBase"), "PlaySkillSE", 1, 0, "String");
      void* va[1] = {il2cpp_string_new(id ? "v_ir3_skill02" : "v_ir3_skill01")}; call(vo, self, va, "PlayVoiceSE"); if (id) { void* ka2[1] = {il2cpp_string_new("ir3_raigeki")}; call(sk, self, ka2, "PlaySkillSE"); } }
    int trig = frames(id ? .25f : .13f), end = frames(id ? .625f : .667f); s.endBreak = sint("GameLogicUpdateManager", "GameFrame") + frames(id ? .3f : .333f); s.fired = false;
    int64_t sub = id ? (r == 1 ? SKILL1_1 : SKILL1) : (r == 1 ? SKILL0_1 : SKILL0);
    void* ca[7] = {e, &id, &trig, &end, &sub, &s.skillEvent, &s.end}; call(find(hk, "ChangeToSklStatus", 7), hl, ca, "ChangeToSklStatus");
    int64_t a0 = ANI0 + (id ? 3 : 0), a1 = a0 + 1, a2 = a0 + 2; void* sa[5] = {e, &a0, &a1, &a2, &tr}; call(pick(hk, "SetAnimate", 5, 4, "Boolean"), hl, sa, "SetAnimate");
    L("iris: skill %d", id + 1);
}
static void h_release(Obj* self, int id, const Method* m) { if (!mine(self)) o_release(self, id, m); }
static void finish(Obj* self, Obj* e, IrisState& s) {
    setb(e, "set_IgnoreGravity", false); s.fired = false; setb(e, "set_SkillEnd", true); C1(e, "set_CurrentActiveSkill", -1); weapon(e);
    switch (I(C(e, "get_AnimateID")) - ANI0) {
        case 0: case 3: setb(e, "set_Dashing", false); if (held(e, 2)) status(e, 1, 1); else status(e, 0, 6); break;
        case 1: case 4: { setb(e, "set_Dashing", false); int z = 0; void* a[2] = {&z, &z}; call(find(il2cpp_object_get_class(e), "SetSpeed", 2), e, a, "SetSpeed"); status(e, 0, 3); break; }
        default: status(e, 7, 0);
    }
}
static void h_check(Obj* self, const Method* m) {
    if (!mine(self)) return o_check(self, m);
    Obj* e = ref(self); IrisState& s = st8(self);
    if (I(C(e, "get_CurMainStatus")) != SKILL || I(C(e, "get_CurrentActiveSkill")) == -1) return;
    Obj* ch = C(e, "IsAnimateIDChanged"); if (ch && *(bool*)il2cpp_object_unbox(ch)) return;
    int now = sint("GameLogicUpdateManager", "GameFrame"), sub = I(C(e, "get_CurSubStatus")); bool k0 = sub == SKILL0 || sub == SKILL0_1, k1 = sub == SKILL1 || sub == SKILL1_1; if (!k0 && !k1) return;
    if (now >= s.end) finish(self, e, s);
    else if (!s.fired && now >= s.skillEvent) { s.fired = true; if (k0) { V3 d = {(float)I(C(e, "get_direction")), 0, 0}; void* a[1] = {&d}; call(find(il2cpp_object_get_class(e), "set_ShootDirection", 1), e, a, "ShootDirection"); } shoot(e, k0 ? 0 : 1); L("iris: fired %d", k0 ? 1 : 2); }
    else if (s.fired && now >= s.endBreak && (held(e, 3) || held(e, 4))) s.end = now + 1;
}
static void h_clear(Obj* self, const Method* m) { if (!mine(self)) return o_clear(self, m); Obj* e = ref(self); weapon(e); st8(self).fired = false; setb(e, "set_IgnoreGravity", false); setb(e, "set_SkillEnd", true); C1(e, "set_CurrentActiveSkill", -1); }
static void h_stun(Obj* self, bool on, const Method* m) { if (!mine(self)) return o_stun(self, on, m); if (on) weapon(ref(self)); }
static void h_start(Obj* self, const Method* m) { if (!mine(self)) return o_start(self, m); st8(self); }
static void h_over(Obj* self, const Method* m) { o_over(self, m); }
static Obj* h_anim(Obj* self, const Method* m) {
    bool linked = ref(self) != nullptr, isMine = g_pending || (linked && mine(self)); L("iris: animation list asked, linked %d, mine %d", linked, isMine); if (!isMine) return o_anim(self, m); g_pending = false;
    Obj* a = il2cpp_array_new(ucls("System", "String"), 6); int i = 0;
    for (const char* n : {"ch107_skill_01_crouch", "ch107_skill_01_stand", "ch107_skill_01_jump", "ch107_skill_02_crouch", "ch107_skill_02_stand", "ch107_skill_02_jump"}) { il2cpp_gc_wbarrier_set_field(a, (void**)&items(a)[i], il2cpp_string_new(n)); i++; }
    return a;
}
// redirect one virtual of the donor: class table entry and method record (heap data, not code)
static bool redirect(const char* name, int argc, void* fn, void** orig) {
    auto m = il2cpp_class_get_method_from_name(g_donor, name, argc); if (!m) { L("iris: donor has no %s", name); return false; }
    void* code = *(void**)m; *orig = code; int n = 0; void** p = (void**)g_donor;
    for (size_t i = 0x80 / 8; i < 0x2000 / 8; i++) if (p[i] == code && p[i + 1] == (void*)m) { p[i] = fn; n++; }
    void** mi = (void**)m; for (int i = 0; i < 2; i++) if (mi[i] == code) mi[i] = fn;
    L("iris: %s redirected (%d table entries)", name, n); return n > 0 || !strcmp(name, "Start");
}
static bool irisInit() {
    g_donor = cls("CH133_Controller"); if (!g_donor) { L("iris: donor missing"); return false; }
    // make sure the runtime has fully set the class up before its table is read
    void* am[1] = {il2cpp_type_get_object(il2cpp_class_get_type(g_donor))}; (void)am; il2cpp_runtime_class_init(g_donor); Obj* tmp = il2cpp_object_new(g_donor); (void)tmp;
    Klass* ms = nested("OrangeCharacter", "MainStatus"); Klass* ss = nested("OrangeCharacter", "SubStatus"); Klass* an = nested("HumanBase", "AnimateId");
    SKILL = enumv(ms, "SKILL"); SKILL0 = enumv(ss, "SKILL0"); SKILL0_1 = enumv(ss, "SKILL0_1"); SKILL1 = enumv(ss, "SKILL1"); SKILL1_1 = enumv(ss, "SKILL1_1"); ANI0 = enumv(an, "ANI_SKILL_START");
    L("iris: SKILL %d SKILL0 %d/%d SKILL1 %d/%d ANI %d (PC: 14, 19/20, 49/50, 65)", SKILL, SKILL0, SKILL0_1, SKILL1, SKILL1_1, ANI0);
    if (SKILL < 0 || SKILL0 < 0 || SKILL1 < 0 || ANI0 < 0) return false;
    return redirect("PlayerPressSkillCharacterCall", 1, (void*)h_press, (void**)&o_press) & redirect("PlayerReleaseSkillCharacterCall", 1, (void*)h_release, (void**)&o_release) &
           redirect("CheckSkill", 0, (void*)h_check, (void**)&o_check) & redirect("ClearSkill", 0, (void*)h_clear, (void**)&o_clear) & redirect("SetStun", 1, (void*)h_stun, (void**)&o_stun) &
           redirect("GetCharacterDependAnimations", 0, (void*)h_anim, (void**)&o_anim) & redirect("Start", 0, (void*)h_start, (void**)&o_start);
}
static Obj* irisType() { return il2cpp_type_get_object(il2cpp_class_get_type(g_donor)); }
