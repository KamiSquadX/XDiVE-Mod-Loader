// Ported character controllers: characters whose controller class exists only in a PC plugin (the "Restored" collab
// mods) get a C++ port here. A port borrows a simple existing controller class (the donor, CH133_Controller): the donor's
// virtual methods are redirected, ported characters run their port, every other character keeps the donor's own code.
// The ports follow the plugins' C# closely; game members are found by name at run time (field, else property).
#include <array>
#include <cmath>
#include <functional>
#include <set>
#include <memory>
#include <tuple>
#include <type_traits>
#define SAFE(what, body) try { body; } catch (...) { L("port: exception in %s", what); }   // a game error must never unwind into the game

struct V2 { float x, y; }; struct V3 { float x, y, z; }; struct Q4 { float x, y, z, w; };
static inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline V2 xy(V3 a) { return {a.x, a.y}; }
static inline V3 v3(V2 a) { return {a.x, a.y, 0}; }
static inline float mag(V2 a) { return sqrtf(a.x * a.x + a.y * a.y); }
static inline float mag(V3 a) { return sqrtf(a.x * a.x + a.y * a.y + a.z * a.z); }
static inline V2 norm(V2 a) { float m = mag(a); return m > 1e-5f ? V2{a.x / m, a.y / m} : V2{0, 0}; }
static inline V3 norm(V3 a) { float m = mag(a); return m > 1e-5f ? a * (1 / m) : V3{0, 0, 0}; }
static inline float dist(V2 a, V2 b) { return mag(V2{a.x - b.x, a.y - b.y}); }
static inline float angle(V2 a, V2 b) { float d = mag(a) * mag(b); if (d < 1e-9f) return 0; float c = (a.x * b.x + a.y * b.y) / d; c = c > 1 ? 1 : c < -1 ? -1 : c; return acosf(c) * 57.29578f; }
static inline float signedAngle(V2 a, V2 b) { float u = angle(a, b); return (a.x * b.y - a.y * b.x) < 0 ? -u : u; }
static inline int sgn(float v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }
static const Q4 QI = {0, 0, 0, 1};
template<class T> struct Nul { T v{}; bool has = false; Nul() {} Nul(T x) : v(x), has(true) {} };   // System.Nullable<T>: value, has_value
struct Coll { bool above, below, left, right, jsbBelow, climbing, descending; float a, b; int v[3]; };  // Controller2D.CollisionInfo
struct OInt { int key, hidden; bool inited; int fake; bool fakeActive; };                               // ObscuredInt
static int oint(const OInt& o) { return o.inited ? (o.hidden ^ o.key) : 0; }

// ---- classes, methods, fields
static Klass* nsk(const char* ns, const char* name) { size_t n; auto as = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &n); for (size_t i = 0; i < n; i++) if (auto k = il2cpp_class_from_name(il2cpp_assembly_get_image(as[i]), ns, name)) return k; return nullptr; }
static Klass* K(const char* full) {   // "Name" or "Namespace.Name"; nested: "Outer/Inner"
    static std::map<std::string, Klass*> c; auto it = c.find(full); if (it != c.end()) return it->second;
    Klass* k = nullptr; const char* sl = strchr(full, '/');
    if (sl) { Klass* o = K(std::string(full, sl - full).c_str()); void* i = nullptr; while (o) { Klass* x = il2cpp_class_get_nested_types(o, &i); if (!x) break; if (!strcmp(il2cpp_class_get_name(x), sl + 1)) { k = x; break; } } }
    else { const char* dot = strrchr(full, '.'); k = dot ? nsk(std::string(full, dot - full).c_str(), dot + 1) : cls(full); }
    if (!k) L("port: class %s missing", full); return c[full] = k;
}
static bool endsWith(const char* s, const std::string& t) { size_t n = strlen(s); return n >= t.size() && !memcmp(s + n - t.size(), t.data(), t.size()); }
static bool hintOk(const Method* m, const char* hint) {   // "Int32,,Transform": each part must end the parameter's type name; empty part = any
    if (!hint) return true; const char* h = hint;
    for (uint32_t i = 0, n = il2cpp_method_get_param_count(m); i < n; i++) {
        const char* e = strchr(h, ','); std::string t = e ? std::string(h, e - h) : std::string(h);
        if (!t.empty() && !endsWith(il2cpp_type_get_name(il2cpp_method_get_param(m, i)), t)) return false;
        if (!e) break; h = e + 1; }
    return true; }
static const Method* M(Klass* k, const char* n, int argc, const char* hint = nullptr, bool quiet = false) {
    static std::map<std::tuple<Klass*, std::string, int, std::string>, const Method*> c; if (!k) return nullptr;
    auto key = std::make_tuple(k, std::string(n), argc, std::string(hint ? hint : "")); auto it = c.find(key); if (it != c.end()) return it->second;
    const Method* r = nullptr;
    for (Klass* x = k; x && !r; x = il2cpp_class_get_parent(x)) { void* it2 = nullptr;
        while (auto m = il2cpp_class_get_methods(x, &it2)) if (!strcmp(il2cpp_method_get_name(m), n) && (argc < 0 || (int)il2cpp_method_get_param_count(m) == argc) && hintOk(m, hint)) { r = m; break; } }
    if (!r && !quiet) L("port: %s.%s(%d%s%s) missing", il2cpp_class_get_name(k), n, argc, hint ? " " : "", hint ? hint : "");
    return c[key] = r; }
static Klass* kof(Obj* o) { return il2cpp_object_get_class(o); }

// ---- calls: Obj* and pointers are passed as they are (objects, ref/out), strings as C strings, values by copy
template<class T> struct Arg { T v; Arg(T x) : v(x) {} void* p() { return &v; } };
template<class T> struct Arg<T*> { T* v; Arg(T* x) : v(x) {} void* p() { return (void*)v; } };
template<> struct Arg<const char*> { Obj* v; Arg(const char* s) : v(s ? il2cpp_string_new(s) : nullptr) {} void* p() { return v; } };
template<> struct Arg<std::nullptr_t> { Arg(std::nullptr_t) {} void* p() { return nullptr; } };
template<class... T> static Obj* invk(const Method* m, void* self, const char* what, T... a) {
    if (!m) return nullptr; std::tuple<Arg<T>...> t{Arg<T>(a)...}; void* arr[sizeof...(T) + 1] = {nullptr};
    std::apply([&](auto&... x) { size_t i = 0; ((arr[i++] = x.p()), ...); (void)i; }, t);
    return call(m, self, arr, what); }
template<class T> struct DA { using type = T; static T conv(T v) { return v; } };
template<> struct DA<const char*> { using type = Obj*; static Obj* conv(const char* s) { return s ? il2cpp_string_new(s) : nullptr; } };
template<> struct DA<std::nullptr_t> { using type = Obj*; static Obj* conv(std::nullptr_t) { return nullptr; } };
template<class R, class... T> static R dcall(const Method* m, void* self, T... a) {   // the method's code, called with the native ABI
    void* fp = *(void**)m; if (!fp) { L("port: %s has no code", il2cpp_method_get_name(m)); return R(); }
    try { uint32_t ifl = 0; if (il2cpp_method_get_flags(m, &ifl) & 0x10) return ((R(*)(typename DA<T>::type..., const Method*))fp)(DA<T>::conv(a)..., m);
          return ((R(*)(void*, typename DA<T>::type..., const Method*))fp)(self, DA<T>::conv(a)..., m); }
    catch (...) { L("port: exception in %s (direct)", il2cpp_method_get_name(m)); return R(); } }
static std::set<const Method*> g_direct, g_generic;   // methods without a runtime invoker / generic instances (always invoked)
template<class R> static R out(Obj* r);
template<class T> struct IsNul : std::false_type {}; template<class T> struct IsNul<Nul<T>> : std::true_type {};
template<class R, class... T> static R callR(const Method* m, void* self, const char* what, T... a) {
    if (!m) return R();
    // optional (Nullable) arguments: runtime_invoke did not hand them to the game as given (shots ignored their direction),
    // so these calls go straight to the method's code, where Nullable<T> is passed by value with the same layout as Nul<T>
    if constexpr ((IsNul<T>::value || ...)) { if (!il2cpp_method_is_generic(m)) return dcall<R>(m, self, a...); }
    if (!g_direct.count(m)) {
        std::tuple<Arg<T>...> t{Arg<T>(a)...}; void* arr[sizeof...(T) + 1] = {nullptr};
        std::apply([&](auto&... x) { size_t i = 0; ((arr[i++] = x.p()), ...); (void)i; }, t);
        Obj* ex = nullptr; Obj* r = il2cpp_runtime_invoke(m, self, arr, &ex);
        if (!ex) return out<R>(r);
        const char* en = il2cpp_class_get_name(kof(ex));
        if (strcmp(en, "ExecutionEngineException") || g_generic.count(m) || il2cpp_method_is_generic(m)) { L("exception in %s: %s", what, en); return R(); }
        g_direct.insert(m); L("port: %s called directly (no invoker)", what); }
    return dcall<R>(m, self, a...); }
template<class R> static R out(Obj* r) {
    if constexpr (std::is_void_v<R>) return; else if constexpr (std::is_pointer_v<R>) return (R)r;
    else { R v{}; if (r) memcpy(&v, il2cpp_object_unbox(r), sizeof(R)); return v; } }
template<class R = Obj*, class... T> static R C(Obj* o, const char* n, T... a) { if (!o) { L("port: %s() on null", n); return R(); } return callR<R>(M(kof(o), n, sizeof...(T)), o, n, a...); }
template<class R = Obj*, class... T> static R CH(Obj* o, const char* n, const char* hint, T... a) { if (!o) { L("port: %s() on null", n); return R(); } return callR<R>(M(kof(o), n, sizeof...(T), hint), o, n, a...); }
template<class R = Obj*, class... T> static R S(const char* k, const char* n, T... a) { return callR<R>(M(K(k), n, sizeof...(T)), nullptr, n, a...); }
template<class R = Obj*, class... T> static R SH(const char* k, const char* n, const char* hint, T... a) { return callR<R>(M(K(k), n, sizeof...(T), hint), nullptr, n, a...); }

struct Acc { void* f = nullptr; const Method* g = nullptr; const Method* s = nullptr; };
static Acc& acc(Klass* k, const char* n) {
    static std::map<std::pair<Klass*, std::string>, Acc> c; auto key = std::make_pair(k, std::string(n)); auto it = c.find(key); if (it != c.end()) return it->second;
    Acc a; a.f = ffind(k, n); if (!a.f) { a.g = M(k, ("get_" + std::string(n)).c_str(), 0, nullptr, true); a.s = M(k, ("set_" + std::string(n)).c_str(), 1, nullptr, true); }
    if (!a.f && !a.g && !a.s) L("port: member %s.%s missing", il2cpp_class_get_name(k), n); return c[key] = a; }
template<class T> static T G(Obj* o, const char* n) { T v{}; if (!o) return v; Acc& a = acc(kof(o), n); if (a.f) il2cpp_field_get_value(o, a.f, &v); else if (a.g) v = callR<T>(a.g, o, n); return v; }
template<class T> static void P(Obj* o, const char* n, T v) {
    if (!o) return; Acc& a = acc(kof(o), n);
    if (a.f) { if constexpr (std::is_pointer_v<T>) il2cpp_field_set_value(o, a.f, (void*)v); else il2cpp_field_set_value(o, a.f, &v); }
    else if (a.s) callR<void>(a.s, o, n, v); }
template<class T> static T SG(const char* k, const char* n) { T v{}; Klass* kk = K(k); void* f = kk ? ffind(kk, n) : nullptr; if (f) il2cpp_field_static_get_value(f, &v); else if (kk) v = callR<T>(M(kk, ("get_" + std::string(n)).c_str(), 0), nullptr, n); return v; }

// ---- objects
static bool alive(Obj* o) { if (!o) return false; void* f = ffind(kof(o), "m_CachedPtr"); if (!f) return true; void* p = nullptr; il2cpp_field_get_value(o, f, &p); return p != nullptr; }
static int len(Obj* a) { return a ? (int)*(uintptr_t*)((char*)a + 0x18) : 0; }
static Obj* at(Obj* a, int i) { return (a && i >= 0 && i < len(a)) ? ((Obj**)((char*)a + 0x20))[i] : nullptr; }
static void put(Obj* a, int i, Obj* v) { if (a && i >= 0 && i < len(a)) il2cpp_gc_wbarrier_set_field(a, (void**)&((Obj**)((char*)a + 0x20))[i], v); }
static Obj* newArr(const char* k, int n) { return il2cpp_array_new(K(k), n); }
static Obj* strs(std::initializer_list<const char*> l) { Obj* a = newArr("System.String", (int)l.size()); int i = 0; for (auto s : l) put(a, i++, il2cpp_string_new(s)); return a; }
static Obj* strs(const std::vector<const char*>& l) { Obj* a = newArr("System.String", (int)l.size()); int i = 0; for (auto s : l) put(a, i++, il2cpp_string_new(s)); return a; }
static Obj* typeOf(const char* k) { Klass* c = K(k); return c ? il2cpp_type_get_object(il2cpp_class_get_type(c)) : nullptr; }
static Obj* comp(Obj* o, const char* k) { return o ? CH(o, "GetComponent", "Type", typeOf(k)) : nullptr; }
static Obj* tfm(Obj* o) { return o ? C(o, "get_transform") : nullptr; }
static Obj* gobj(Obj* o) { return o ? C(o, "get_gameObject") : nullptr; }
static V3 pos(Obj* t) { return t ? C<V3>(t, "get_position") : V3{0, 0, 0}; }
static void setActive(Obj* go, bool on) { if (go) C(go, "SetActive", on); }
static int unboxInt(Obj* b) { return b ? *(int*)il2cpp_object_unbox(b) : 0; }
static int vint(float f) { return SH<int>("VInt", "op_Explicit", "Single", f); }
static float now() { return S<float>("UnityEngine.Time", "get_time"); }
static Obj* single(const char* k) { return S(k, "get_Instance"); }
static const Method* gen(const Method* m, std::initializer_list<const char*> types);
static Obj* compsIn(Obj* o, const char* k, bool inactive) {   // Component/GameObject.GetComponentsInChildren<k>(inactive)
    if (!o) return nullptr; const Method* g = gen(M(kof(o), "GetComponentsInChildren", 1, "Boolean"), {k}); return g ? out<Obj*>(invk(g, o, "GetComponentsInChildren", inactive)) : nullptr; }
static Obj* kidsOf(Obj* t) { return compsIn(t, "UnityEngine.Transform", true); }
static Obj* child(Obj* kids, const char* n, bool eq) { return SH("OrangeBattleUtility", "FindChildRecursive", "Transform[],String,Boolean", kids, n, eq); }
static Obj* children(Obj* kids, const char* n, bool eq) { return SH("OrangeBattleUtility", "FindMultiChildRecursive", "Transform[],String,Boolean", kids, n, eq); }
static Obj* newPoint(Obj* parent, const char* name, V3 lp) {
    Obj* g = il2cpp_object_new(K("UnityEngine.GameObject")); invk(M(K("UnityEngine.GameObject"), ".ctor", 1, "String"), g, "GameObject", name);
    Obj* t = tfm(g); if (parent) CH(t, "SetParent", "Transform", parent); C(t, "set_localPosition", lp); return t; }
static void ps(Obj* p, bool play) { if (p) CH(p, play ? "Play" : "Stop", "Boolean", true); }
static bool psPlaying(Obj* p) { return p && C<bool>(p, "get_isPlaying"); }
static void rend(Obj* r, bool on) { if (r) C(r, "set_enabled", on); }
static Obj* toPool(Obj* o) { if (alive(o)) C(o, "BackToPool"); return nullptr; }
static const Method* gen(const Method* m, std::initializer_list<const char*> types) {   // generic method instance (shared generics)
    static std::map<std::pair<const Method*, std::string>, const Method*> c; if (!m) return nullptr; std::string key; for (auto t : types) key += std::string(t) + ";";
    auto it = c.find({m, key}); if (it != c.end()) return it->second;
    Obj* ro = il2cpp_method_get_object(m, nullptr); Obj* ta = il2cpp_array_new(K("System.Type"), types.size()); int i = 0; for (auto t : types) put(ta, i++, typeOf(t));
    Obj* gm = ro ? invk(M(kof(ro), "MakeGenericMethod", 1), ro, "MakeGenericMethod", ta) : nullptr; const Method* r = gm ? il2cpp_method_get_from_reflection(gm) : nullptr;
    if (!r) L("port: generic %s<%s> unavailable", il2cpp_method_get_name(m), key.c_str()); else g_generic.insert(r); return c[{m, key}] = r; }

// ---- keeps an object alive while C++ holds it
struct Ref { Obj* o = nullptr; void* h = nullptr;   // Unity 6 GC handles are pointer-sized
    Ref() {} Ref(const Ref&) = delete; ~Ref() { if (h) il2cpp_gchandle_free(h); }
    Ref& operator=(Obj* x) { if (x == o) return *this; if (h) il2cpp_gchandle_free(h); o = x; h = x ? il2cpp_gchandle_new(x, false) : nullptr; return *this; }
    operator Obj*() const { return o; } Obj* operator->() const { return o; } };

// ---- delegates backed by C++ functions: fn(Obj* target, args..., const Method*)
static const Method* delegateTemplate(int argc) {   // any plain instance method with argc parameters (its code is replaced in the delegate)
    static std::map<int, const Method*> c; auto it = c.find(argc); if (it != c.end()) return it->second; const Method* r = nullptr;
    for (const char* k : {"OrangeCharacter", "StageObjBase", "CharacterControlBase", "PerBuffManager"}) { void* i = nullptr; Klass* kk = K(k);
        while (kk && !r) { auto m = il2cpp_class_get_methods(kk, &i); if (!m) break; uint32_t ifl = 0, fl = il2cpp_method_get_flags(m, &ifl);
            if (!(fl & 0x10) && !(fl & 0x40) && !(fl & 0x400) && (int)il2cpp_method_get_param_count(m) == argc && *(void**)m && strcmp(il2cpp_method_get_name(m), ".ctor")) r = m; }
        if (r) break; }
    if (!r) L("port: no delegate template for %d parameters", argc); return c[argc] = r; }
static Obj* mkdel(Klass* dk, Obj* target, void* fn) {
    if (!dk) return nullptr; const Method* inv = M(dk, "Invoke", -1); if (!inv) return nullptr;
    const Method* t = delegateTemplate((int)il2cpp_method_get_param_count(inv)); if (!t) return nullptr;
    Obj* d = il2cpp_object_new(dk); intptr_t mp = (intptr_t)t; invk(M(dk, ".ctor", 2), d, "delegate", target, &mp);
    void* code = ((void**)t)[0]; void* vcode = ((void**)t)[1]; int n = 0;
    for (int i = 2; i < 14; i++) { void** p = (void**)d + i; if (*p && (*p == code || *p == vcode)) { *p = fn; n++; } }
    static bool told; if (!told) { told = true; L("port: delegate made (%d code pointers set)", n); }
    return d; }
static Klass* fieldClass(Klass* k, const char* field) { void* f = ffind(k, field); if (!f) { L("port: no field %s", field); return nullptr; } return il2cpp_class_from_type(il2cpp_field_get_type(f)); }
static Klass* paramClass(const Method* m, int i) { return m ? il2cpp_class_from_type(il2cpp_method_get_param(m, i)) : nullptr; }

// ---- per-character state
struct Port;
struct PortDef { int id; const char* name; Port* (*make)(); std::vector<const char*> anims, blend; std::vector<std::vector<const char*>> tree; int weaponType = -1; std::vector<const char*> uSrc, uDst; const char* tpInFx = nullptr; };
static std::vector<PortDef> g_defs; static std::map<Obj*, std::unique_ptr<Port>> g_live; static int g_pendingChar; static Klass* g_donor;
static Obj* cch() { return single("CharacterControlHelper"); }
static Obj* input() { return single("InputStorage"); }
struct Port {
    Ref self, E; const PortDef* def = nullptr; bool started = false;
    int nowFrame = 0, skillEventFrame = 0, endFrame = 0, endBreakFrame = 0; bool isSkillEventEnd = false;
    std::vector<std::pair<float, std::function<void()>>> later;
    virtual ~Port() {}
    virtual void start() {} virtual void delegates() {}
    virtual void press(int) {} virtual void release(int) {} virtual void check() {} virtual void clear() {}
    virtual bool stun(bool) { return false; } virtual bool dead() { return false; } virtual bool cont() { return false; } virtual bool extraInit() { return false; }
    virtual bool bullet(Obj*) { return false; } virtual int guard(Obj*) { return -1; } virtual bool rush(Obj*) { return false; } virtual bool sync(V3, Obj*) { return false; }
    virtual void logic() {}
    // delegate targets
    virtual void setStatus(int, int) {} virtual void animEnd(int, int) {} virtual void tpIn() {} virtual void tpOut() {} virtual void stTpIn() {} virtual void stTpOut() {}
    virtual void tpOutFx() {} virtual void lockDir() {} virtual void combo(Obj*) {} virtual void guardHurt(Obj*) {} virtual void hit(Obj*, int) {}
    // ---- helpers named after the game's
    void after(float sec, std::function<void()> f) { later.push_back({now() + sec, std::move(f)}); }
    static int frame() { return SG<int>("GameLogicUpdateManager", "GameFrame"); }
    static float frameLen() { return SG<float>("GameLogicUpdateManager", "m_fFrameLen"); }
    static int F(double s) { float l = frameLen(); return l > 0 ? (int)(s / l) : 1; }
    Obj* skills() { return G<Obj*>(E, "PlayerSkills"); } Obj* skill(int i) { return at(skills(), i); }
    int reload(Obj* ws) { return G<int>(ws, "Reload_index"); }
    int cur() { return G<int>(E, "CurrentActiveSkill"); } void setCur(int v) { P(E, "CurrentActiveSkill", v); }
    int mainSt() { return G<int>(E, "CurMainStatus"); } int subSt() { return G<int>(E, "CurSubStatus"); }
    bool animChanged() { return C<bool>(E, "IsAnimateIDChanged"); }
    bool keyTrig(int id) { return CH<bool>(E, "CheckUseSkillKeyTrigger", "Int32,Boolean", id, true); }
    void toSkl(int id, int trig, int end, int sub) { CH(cch(), "ChangeToSklStatus", "OrangeCharacter", (Obj*)E, id, trig, end, sub, &skillEventFrame, &endFrame); }
    void toNext(int trig, int end, int sub) { C(cch(), "ChangeToNextStatus", (Obj*)E, trig, end, sub, &skillEventFrame, &endFrame); }
    void setAnimate(int a, int b, int c) { CH(cch(), "SetAnimate", "OrangeCharacter,AnimateId,AnimateId,AnimateId,Boolean", (Obj*)E, a, b, c, true); }
    void animId(int a) { C(E, "SetAnimateId", a); }
    int animateId() { return G<int>(E, "AnimateID"); }
    void pushSkl(Obj* t, int mag, int rl, int8_t shoot, bool passive) { CH(cch(), "PushBulletSkl", "OrangeCharacter,Transform,MagazineType", (Obj*)E, t, mag, rl, shoot, passive); }
    void pushSklDir(Obj* t, V3 d, int mag, int rl, int8_t shoot, bool passive) { CH(cch(), "PushBulletSkl", "OrangeCharacter,Transform,Vector3", (Obj*)E, t, d, mag, rl, shoot, passive); }
    void turnToAim() { C(cch(), "TurnToAimTarget", (Obj*)E); }
    void shootDirByAim() { C(cch(), "UpdateShootDirByAimDir", (Obj*)E); }
    void breakFrame() { C(cch(), "CheckBreakFrame", userId(), &endFrame); }
    Obj* userId() { return G<Obj*>(E, "UserID"); }
    bool held(int b) { return C<bool>(input(), "IsHeld", userId(), b); }
    bool pressed(int b) { return C<bool>(input(), "IsPressed", userId(), b); }
    bool released(int b) { return C<bool>(input(), "IsReleased", userId(), b); }
    bool anyHeld() { return C<bool>(input(), "IsAnyHeld", userId()); }
    void status(int m, int s) { C(E, "SetStatus", m, s); }
    void speed(int x, int y) { C(E, "SetSpeed", x, y); }
    void hspeed(int x) { C(E, "SetHorizontalSpeed", x); }
    void gravity(bool ignore) { P(E, "IgnoreGravity", ignore); } bool ignoresGravity() { return G<bool>(E, "IgnoreGravity"); }
    void gravityMul(float f) { P(E, "GravityMultiplier", vint(f)); }
    void skillEnd(bool v) { P(E, "SkillEnd", v); } void dashing(bool v) { P(E, "Dashing", v); } void shoot(int8_t v) { P(E, "IsShoot", v); }
    void fresh() { P(E, "FreshBullet", true); }
    void weaponOn() { C(E, "EnableCurrentWeapon"); }
    Obj* curWeapon() { return C(E, "GetCurrentWeaponObj"); } Obj* curSkill() { return C(E, "GetCurrentSkillObj"); }
    void weaponOff(float t) { CH(E, "DisableWeaponMesh", "WeaponStruct,Single", curWeapon(), t); }
    bool weaponIdx() { return C<bool>(E, "CheckCurrentWeaponIndex"); }
    void handMesh(bool on) { C(E, "EnableHandMesh", on); }
    int dir() { return G<int>(E, "direction"); } void setDir(int d) { P(E, "direction", d); }
    int cdir() { return G<int>(E, "_characterDirection"); } void setCdir(int d) { P(E, "_characterDirection", d); }
    V3 shootDir() { return G<V3>(E, "ShootDirection"); } void setShootDir(V3 d) { P(E, "ShootDirection", d); }
    // a shot's direction: none while auto-aim has a target, so the game aims the bullet at that target when it fires
    // (its CreateBulletDetail calibrates toward the target only when no direction was given); otherwise the given one
    Obj* aimTarget() { Obj* sys = G<bool>(E, "UseAutoAim") ? G<Obj*>(E, "PlayerAutoAimSystem") : nullptr; Obj* t = sys ? G<Obj*>(sys, "AutoAimTarget") : nullptr; return alive(t) ? t : nullptr; }
    Nul<V3> shotDir(V3 d) { return aimTarget() ? Nul<V3>() : Nul<V3>(d); }
    void aimLog(const char* what, V3 d) {   // diagnostics for shots that go the wrong way
        Obj* sys = G<Obj*>(E, "PlayerAutoAimSystem"); Obj* t = sys ? G<Obj*>(sys, "AutoAimTarget") : nullptr; V3 me = aimPos(), tp = t ? G<V3>(t, "AimPosition") : me;
        L("aim %s: direction %d, facing %d, auto-aim %d, target %s dx %.2f dy %.2f, shot (%.2f, %.2f)", what, dir(), cdir(), (int)G<bool>(E, "UseAutoAim"), t ? "yes" : "no", tp.x - me.x, tp.y - me.y, d.x, d.y); }
    Obj* model() { return G<Obj*>(E, "ModelTransform"); } Obj* aimT() { return G<Obj*>(E, "AimTransform"); } V3 aimPos() { return G<V3>(E, "AimPosition"); }
    Obj* etf() { return G<Obj*>(E, "_transform"); }
    bool local() { return G<bool>(E, "IsLocalPlayer"); }
    bool inGround() { return G<bool>(E, "IsInGround"); }
    Coll coll() { return G<Coll>(G<Obj*>(E, "Controller"), "Collisions"); }
    float curFrame() { return G<float>(E, "CurrentFrame"); }
    void animSpeed(float s) { Obj* a = G<Obj*>(G<Obj*>(E, "Animator"), "_animator"); if (a) C(a, "set_speed", s); }
    Obj* buffs() { return G<Obj*>(E, "selfBuffManager"); }
    bool hasCond(int id) { return CH<bool>(buffs(), "CheckHasEffectByCONDITIONID", "Int32,Int32", id, 0); }
    void removeCond(int id) { CH(buffs(), "RemoveBuffByCONDITIONID", "Int32,Boolean", id, true); }
    int hp() { return oint(G<OInt>(E, "Hp")); }
    Obj* extra(int i) { return at(G<Obj*>(E, "ExtraTransforms"), i); }
    void setExtras(std::initializer_list<Obj*> l) { Obj* a = newArr("UnityEngine.Transform", (int)l.size()); int i = 0; for (Obj* t : l) put(a, i++, t); P(E, "ExtraTransforms", a); }
    Obj* shootTf(Obj* ws, int i = 0) { return at(G<Obj*>(ws, "ShootTransform"), i); }
    void setShootTf(Obj* ws, int i, Obj* t) { put(G<Obj*>(ws, "ShootTransform"), i, t); }
    void passive(int id, Obj* ws, Obj* t, Nul<V3> d = {}, Nul<int> idx = {}) { CH(E, "CheckUsePassiveSkill", "Int32,WeaponStatus", id, G<Obj*>(ws, "weaponStatus"), t, d, idx); }
    void passiveT(int id, Obj* table, Obj* ws, Obj* t) { CH(E, "CheckUsePassiveSkill", "Int32,SKILL_TABLE", id, table, G<Obj*>(ws, "weaponStatus"), t, Nul<V3>()); }
    void skillCD(Obj* ws) { SH("OrangeBattleUtility", "UpdateSkillCD", "WeaponStruct", ws); }
    Obj* fastBullet(Obj* ws, int i) { return at(G<Obj*>(ws, "FastBulletDatas"), i); }
    int tid(Obj* table) { return G<int>(table, "n_ID"); }
    void comboRemove(int id) { C(E, "RemoveComboSkillBuff", id); } void comboTrigger(int id) { C(E, "TriggerComboSkillBuff", id); }
    void pushDetail(Obj* table, Obj* weaponStatus, Obj* t, int lv, Nul<V3> d = {}, Obj* hitCB = nullptr) {
        CH(E, "PushBulletDetail", "SKILL_TABLE,WeaponStatus,Transform,Int32", table, weaponStatus, t, lv, d, true, Nul<int>(), hitCB); }
    // put clips from the character's own animation bundle straight into its animator (the PC plugins' UpdateUniqueMotion / AddCharacterDependAnimationsBlendTree)
    int setClips(const std::vector<const char*>& src, const std::vector<const char*>& dst) {
        Obj* an = G<Obj*>(G<Obj*>(E, "Animator"), "_animator"); Obj* ctl = an ? C(an, "get_runtimeAnimatorController") : nullptr;
        const Method* get = gen(M(K("AssetsBundleManager"), "GetAssstSync", 2), {"UnityEngine.AnimationClip"}); Obj* abm = single("AssetsBundleManager");
        if (!ctl || !get || !abm) { L("port: %s clips not set (animator %d, loader %d)", def->name, ctl != nullptr, get != nullptr); return 0; }
        std::string bundle = "model/animation/character/" + str(G<Obj*>(G<Obj*>(E, "CharacterData"), "s_MODEL")); int n = 0;
        for (size_t i = 0; i < src.size() && i < dst.size(); i++) { Obj* clip = out<Obj*>(invk(get, abm, "GetAssstSync", bundle.c_str(), dst[i]));
            if (!clip) { L("port: %s clip %s missing in %s", def->name, dst[i], bundle.c_str()); continue; } CH(ctl, "set_Item", "String,AnimationClip", src[i], clip); n++; }
        C(an, "set_runtimeAnimatorController", ctl); L("port: %s clips set: %d of %zu", def->name, n, src.size()); return n; }
    void voice(const char* s) { CH(self, "PlayVoiceSE", "String", s); } void skillSE(const char* s) { CH(self, "PlaySkillSE", "String", s); }
    static void fxPreload(const char* n, int count) { CH(single("FxManager"), "PreloadFx", "String,Int32,Callback", n, count, nullptr); }
    static void fxAt(const char* n, V3 p, Q4 q) { invk(gen(M(K("FxManager"), "Play", 4, "String,Vector3,Quaternion,Object[]"), {"FxBase"}), single("FxManager"), n, n, p, q, nullptr); }
    static void fxOn(const char* n, Obj* t, Q4 q) { invk(gen(M(K("FxManager"), "Play", 4, "String,Transform,Quaternion,Object[]"), {"FxBase"}), single("FxManager"), n, n, t, q, nullptr); }
    static Obj* fxRetOn(const char* n, Obj* t, Q4 q) { return out<Obj*>(invk(gen(M(K("FxManager"), "PlayReturn", 4, "String,Transform"), {"FxBase"}), single("FxManager"), n, n, t, q, nullptr)); }
    static Obj* fxRetAt(const char* n, V3 p, Q4 q) { return out<Obj*>(invk(gen(M(K("FxManager"), "PlayReturn", 4, "String,Vector3"), {"FxBase"}), single("FxManager"), n, n, p, q, nullptr)); }
    static Q4 qNormal() { return SG<Q4>("OrangeCharacter", "NormalQuaternion"); } static Q4 qReversed() { return SG<Q4>("OrangeCharacter", "ReversedQuaternion"); }
    static Q4 qbNormal() { return SG<Q4>("OrangeBattleUtility", "QuaternionNormal"); } static Q4 qbReverse() { return SG<Q4>("OrangeBattleUtility", "QuaternionReverse"); }
    static int walk() { return SG<int>("OrangeCharacter", "WalkSpeed"); } static int jump() { return SG<int>("OrangeCharacter", "JumpSpeed"); } static int dash() { return SG<int>("OrangeCharacter", "DashSpeed"); }
    static Obj* skillTable(int id) {   // a fresh copy of a SKILL_TABLE row (OrangeGameUtility.TryGetNewValue)
        Obj* dict = G<Obj*>(single("OrangeDataManager"), "SKILL_TABLE_DICT"); Obj* r = nullptr; if (!dict) return nullptr;
        Obj* ok = invk(M(K("OrangeGameUtility"), "TryGetNewValue", 3), nullptr, "TryGetNewValue", dict, id, &r); return ok && *(bool*)il2cpp_object_unbox(ok) ? r : nullptr; }
    void recalc(Ref& table) { Obj* t = table; C(G<Obj*>(E, "tRefPassiveskill"), "ReCalcuSkill", &t); table = t; }
    static void poolBase(const char* bulletClass, const char* bundle, const char* item, int count, Obj* cb = nullptr) {
        invk(gen(M(K("PoolManager"), "CreatePoolBase", 4, "String,String,Int32,Callback"), {bulletClass}), single("PoolManager"), "CreatePoolBase", bundle, item, count, cb); }
    static Obj* poolGet(const char* cls_, const char* item) { return out<Obj*>(invk(gen(M(K("PoolManager"), "GetPoolObj", 1), {cls_}), single("PoolManager"), "GetPoolObj", item)); }
    static bool preloaded(const char* item) { return C<bool>(single("PoolManager"), "IsPreload", item); }
    Obj* del(const char* evtField, void* fn) { Obj* d = mkdel(fieldClass(kof(E), evtField), self, fn); if (d) P(E, evtField, d); else L("port: %s not set", evtField); return d; }
    Obj* bc() { return G<Obj*>(E, "BulletCollider"); }
    void colliderSet(Obj* table, Obj* ws) {   // the character's own collide bullet, as the controllers set it up
        Obj* b = bc(); int rec = G<int>(E, "nBulletRecordID"); P(E, "nBulletRecordID", rec + 1);
        CH(b, "UpdateBulletData", "SKILL_TABLE,String,Int32,Int32,Int32", table, G<Obj*>(E, "sPlayerName"), C<int>(E, "GetNowRecordNO"), rec, dir());
        CH(b, "SetBulletAtk", "WeaponStatus", G<Obj*>(ws, "weaponStatus"), C(buffs(), "get_sBuffStatus"), nullptr);
        P(b, "BulletLevel", G<int>(ws, "SkillLV")); CH(b, "Active", "LayerMask", G<int>(E, "TargetMask")); }
    void analog(int btn, bool on) { if (M(kof(E), "SetVirtualButtonAnalog", 2, nullptr, true)) C(E, "SetVirtualButtonAnalog", btn, on); }
};
static Obj* ref(Obj* self) { return fget(self, "_refEntity"); }
static int charId(Obj* e) { void* f = ffind(kof(e), "CharacterID"); int v = -1; if (f) il2cpp_field_get_value(e, f, &v); return v; }
static const PortDef* defById(int id) { for (auto& d : g_defs) if (d.id == id) return &d; return nullptr; }
// pendingOk: while the character is still being set up (_refEntity set but its CharacterID not filled in yet), use the character the factory was just asked for
static const PortDef* defOf(Obj* self, bool pendingOk = false) {
    Obj* e = ref(self); int id = e ? charId(e) : -1; const PortDef* d = e ? defById(id) : nullptr; if (d || !pendingOk) return d;
    return (!e || id <= 0 || id == g_pendingChar) ? defById(g_pendingChar) : nullptr; }
static Port* portOf(Obj* self) { auto it = g_live.find(self); return it == g_live.end() ? nullptr : it->second.get(); }
static Port* portFor(Obj* self) {   // the port of a ported character's controller (made on first use)
    const PortDef* d = defOf(self); if (!d) return nullptr; Port* p = portOf(self); Obj* e = ref(self);
    if (p && p->def == d && (Obj*)p->E == e) return p;
    p = d->make(); p->def = d; p->self = self; p->E = e; g_live[self].reset(p); L("port: %s controller linked", d->name); return p; }
static void portTick() {   // every frame on the main thread: delayed actions, per-frame logic, forget destroyed controllers
    if (g_live.empty()) return; std::vector<Obj*> keys; for (auto& kv : g_live) keys.push_back(kv.first); float t = -1;
    for (Obj* k : keys) { Port* p = portOf(k); if (!p) continue;
        if (!alive(p->self) || !alive(p->E)) { g_live.erase(k); continue; }
        if (!p->later.empty()) { if (t < 0) t = now(); for (size_t i = 0; i < p->later.size();) if (p->later[i].first <= t) { auto f = std::move(p->later[i].second); p->later.erase(p->later.begin() + i); SAFE("delayed", f()); if (!portOf(k)) break; } else i++; }
        if ((p = portOf(k)) && p->started) SAFE("logic", p->logic()); } }

// ---- donor redirection
#define VH(name, R, ...) static R (*o_##name)(Obj*, ##__VA_ARGS__, const Method*); static void* b_##name;
VH(Start, void) VH(Override, void) VH(Press, void, int) VH(Release, void, int) VH(Check, void) VH(Clear, void) VH(Stun, void, bool) VH(Dead, void) VH(Cont, void) VH(ExtraInit, void)
VH(Bullet, void, Obj*) VH(Guard, bool, Obj*) VH(Rush, void, Obj*) VH(Sync, void, V3, Obj*) VH(Anims, Obj*) VH(Blend, Obj*) VH(Tree, Obj*) VH(WType, int) VH(Unique, void, Obj**, Obj**) VH(TpFx, Obj*)
#undef VH
#define BASE(name, R, ...) ((R(*)(Obj*, ##__VA_ARGS__, const Method*))b_##name)
static void h_Start(Obj* s, const Method* m) { if (!defOf(s)) return o_Start(s, m); if (b_Start) BASE(Start, void)(s, m); if (Port* p = portFor(s)) { SAFE("start", p->start()); p->started = true; L("port: %s ready", p->def->name); } }
static void h_Override(Obj* s, const Method* m) { if (!defOf(s)) return o_Override(s, m); if (b_Override) BASE(Override, void)(s, m); if (Port* p = portFor(s)) SAFE("delegates", p->delegates()); }
static void h_Press(Obj* s, int id, const Method* m) { if (!defOf(s)) return o_Press(s, id, m); if (Port* p = portFor(s)) SAFE("press", p->press(id)); }
static void h_Release(Obj* s, int id, const Method* m) { if (!defOf(s)) return o_Release(s, id, m); if (Port* p = portFor(s)) SAFE("release", p->release(id)); }
static void h_Check(Obj* s, const Method* m) { if (!defOf(s)) return o_Check(s, m); if (Port* p = portFor(s)) SAFE("check", p->check()); }
static void h_Clear(Obj* s, const Method* m) { if (!defOf(s)) return o_Clear(s, m); if (Port* p = portFor(s)) SAFE("clear", p->clear()); }
static void h_Stun(Obj* s, bool on, const Method* m) { if (!defOf(s)) return o_Stun(s, on, m); Port* p = portFor(s); if ((!p || !p->stun(on)) && b_Stun) BASE(Stun, void, bool)(s, on, m); }
static void h_Dead(Obj* s, const Method* m) { if (!defOf(s)) return o_Dead(s, m); Port* p = portFor(s); if ((!p || !p->dead()) && b_Dead) BASE(Dead, void)(s, m); }
static void h_Cont(Obj* s, const Method* m) { if (!defOf(s)) return o_Cont(s, m); Port* p = portFor(s); if ((!p || !p->cont()) && b_Cont) BASE(Cont, void)(s, m); }
static void h_ExtraInit(Obj* s, const Method* m) { if (!defOf(s)) return o_ExtraInit(s, m); Port* p = portFor(s); if ((!p || !p->extraInit()) && b_ExtraInit) BASE(ExtraInit, void)(s, m); }
static void h_Bullet(Obj* s, Obj* w, const Method* m) { if (!defOf(s)) return o_Bullet(s, w, m); Port* p = portFor(s); if ((!p || !p->bullet(w)) && b_Bullet) BASE(Bullet, void, Obj*)(s, w, m); }
static bool h_Guard(Obj* s, Obj* hp, const Method* m) { if (!defOf(s)) return o_Guard(s, hp, m); Port* p = portFor(s); int r = p ? p->guard(hp) : -1; if (r >= 0) return r; return b_Guard ? BASE(Guard, bool, Obj*)(s, hp, m) : false; }
static void h_Rush(Obj* s, Obj* b, const Method* m) { if (!defOf(s)) return o_Rush(s, b, m); Port* p = portFor(s); if ((!p || !p->rush(b)) && b_Rush) BASE(Rush, void, Obj*)(s, b, m); }
static void h_Sync(Obj* s, V3 d, Obj* t, const Method* m) { if (!defOf(s)) return o_Sync(s, d, t, m); Port* p = portFor(s); if ((!p || !p->sync(d, t)) && b_Sync) BASE(Sync, void, V3, Obj*)(s, d, t, m); }
static Obj* h_Anims(Obj* s, const Method* m) { const PortDef* d = defOf(s, true);
    if (!d) { if (g_pendingChar) { Obj* e = ref(s); L("port: animations asked for character %d while %d is loading: donor's list used", e ? charId(e) : -1, g_pendingChar); } return o_Anims(s, m); } L("port: %s animations", d->name); return strs(d->anims); }
static Obj* h_Blend(Obj* s, const Method* m) { const PortDef* d = defOf(s, true); if (!d) return o_Blend(s, m); if (d->blend.empty()) return b_Blend ? BASE(Blend, Obj*)(s, m) : nullptr; return strs(d->blend); }
static Obj* h_Tree(Obj* s, const Method* m) { const PortDef* d = defOf(s, true); if (!d) return o_Tree(s, m); if (d->tree.empty()) return b_Tree ? BASE(Tree, Obj*)(s, m) : nullptr;
    Obj* a = il2cpp_array_new(il2cpp_object_get_class(strs({})), (int)d->tree.size()); for (size_t i = 0; i < d->tree.size(); i++) put(a, (int)i, strs(d->tree[i])); return a; }
static Obj* h_TpFx(Obj* s, const Method* m) { const PortDef* d = defOf(s, true); if (!d) return o_TpFx(s, m); if (!d->tpInFx) return b_TpFx ? BASE(TpFx, Obj*)(s, m) : nullptr; return il2cpp_string_new(d->tpInFx); }
static int h_WType(Obj* s, const Method* m) { const PortDef* d = defOf(s, true); if (!d) return o_WType(s, m); if (d->weaponType >= 0) return d->weaponType; return b_WType ? BASE(WType, int)(s, m) : 0; }
static void h_Unique(Obj* s, Obj** src, Obj** dst, const Method* m) { const PortDef* d = defOf(s, true); if (!d) return o_Unique(s, src, dst, m);
    if (d->uSrc.empty()) { if (b_Unique) BASE(Unique, void, Obj**, Obj**)(s, src, dst, m); return; } *src = strs(d->uSrc); *dst = strs(d->uDst); }
// one virtual of the donor: its class table entries (and, for the donor's own methods, the method record) point at the hook
static bool redirect(const char* name, int argc, const char* hint, void* fn, void** orig, void** base) {
    const Method* m = M(g_donor, name, argc, hint); if (!m) return false;
    void* code = *(void**)m; *orig = code; const Method* bm = M(K("CharacterControlBase"), name, argc, hint, true); *base = bm ? *(void**)bm : nullptr;
    int n = 0; void** p = (void**)g_donor; for (size_t i = 0x80 / 8; i < 0x2000 / 8; i++) if (p[i] == code && p[i + 1] == (void*)m) { p[i] = fn; n++; }
    bool own = il2cpp_method_get_class(m) == g_donor; if (own) { void** mi = (void**)m; for (int i = 0; i < 2; i++) if (mi[i] == code) mi[i] = fn; }
    if (!n && !(own && !strcmp(name, "Start"))) { L("port: %s not redirected", name); return false; } return true; }
static bool portsInit() {
    g_donor = cls("CH133_Controller"); if (!g_donor) { L("port: donor class missing"); return false; }
    il2cpp_runtime_class_init(g_donor); il2cpp_object_new(g_donor);
    bool ok = true;
#define R(n, a, h, x) ok &= redirect(n, a, h, (void*)h_##x, (void**)&o_##x, &b_##x);
    R("Start", 0, nullptr, Start) R("OverrideDelegateEvent", 0, nullptr, Override) R("PlayerPressSkillCharacterCall", 1, nullptr, Press) R("PlayerReleaseSkillCharacterCall", 1, nullptr, Release)
    R("CheckSkill", 0, nullptr, Check) R("ClearSkill", 0, nullptr, Clear) R("SetStun", 1, nullptr, Stun) R("ControlCharacterDead", 0, nullptr, Dead) R("ControlCharacterContinue", 0, nullptr, Cont)
    R("ExtraVariableInit", 0, nullptr, ExtraInit) R("CreateSkillBullet", 1, "WeaponStruct", Bullet) R("GuardCalculate", 1, nullptr, Guard) R("SetRushBullet", 1, nullptr, Rush)
    R("SyncSkillDirection", 2, nullptr, Sync) R("GetCharacterDependAnimations", 0, nullptr, Anims) R("GetCharacterDependBlendAnimations", 0, nullptr, Blend)
    R("GetCharacterDependAnimationsBlendTree", 0, nullptr, Tree) R("GetUniqueWeaponType", 0, nullptr, WType) R("GetUniqueMotion", 2, nullptr, Unique)
    R("GetTeleportInExtraEffect", 0, nullptr, TpFx)
#undef R
    L("port: donor ready%s, %zu characters", ok ? "" : " (some methods missing)", g_defs.size()); return true; }
static Obj* donorType() { return il2cpp_type_get_object(il2cpp_class_get_type(g_donor)); }

// ---- delegate trampolines (target = the controller)
#define TR0(n) static void tr_##n(Obj* s, const Method*) { if (Port* p = portOf(s)) SAFE(#n, p->n()); }
TR0(tpIn) TR0(tpOut) TR0(stTpIn) TR0(stTpOut) TR0(tpOutFx) TR0(lockDir)
#undef TR0
static void tr_setStatus(Obj* s, int a, int b, const Method*) { if (Port* p = portOf(s)) SAFE("event", p->setStatus(a, b)); }
static void tr_animEnd(Obj* s, int a, int b, const Method*) { if (Port* p = portOf(s)) SAFE("event", p->animEnd(a, b)); }
static void tr_combo(Obj* s, Obj* arr, const Method*) { if (Port* p = portOf(s)) SAFE("event", p->combo(arr)); }
static void tr_guardHurt(Obj* s, Obj* hp, const Method*) { if (Port* p = portOf(s)) SAFE("event", p->guardHurt(hp)); }
static bool tr_guardCalc(Obj* s, Obj* hp, const Method*) { Port* p = portOf(s); return p && p->guard(hp) > 0; }
static void tr_hit0(Obj* s, Obj* o, const Method*) { if (Port* p = portOf(s)) SAFE("event", p->hit(o, 0)); }
static void tr_hit1(Obj* s, Obj* o, const Method*) { if (Port* p = portOf(s)) SAFE("event", p->hit(o, 1)); }
static void tr_nop(Obj*, const Method*) {}
