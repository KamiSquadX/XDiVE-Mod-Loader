// Monster Hunter collab (MonHunCollabRestored 1.0.2): the 7 restored characters, ported from the plugin's C# controllers.
//   CH091 (72) Hunter, bowgun   CH092 (71) Hunter, katana   CH093 (73) Rathalos Armor X   CH106 (101) Crimson Valstrax Zero
//   CH107 (102) Zinogre Iris    CH129 (126) Shagaru Armor X  CH130 (127) Gore iCO
// Coroutines become delayed actions (Port::after); Tangerine's LogicUpdate becomes Port::logic (every frame).
static bool g_mhrOnlineTTS = true;   // config "Rathalos Armor X / Online Movement" (default on)
struct RefList { std::vector<std::unique_ptr<Ref>> v; void clear() { v.clear(); } void add(Obj* o) { v.emplace_back(new Ref()); *v.back() = o; } };
static std::string sname(Obj* o) { return o ? str(C(o, "get_name")) : std::string(); }
static bool isA(Obj* o, const char* k) { Klass* c = K(k); for (Klass* x = o ? kof(o) : nullptr; x; x = il2cpp_class_get_parent(x)) if (x == c) return true; return false; }
static void fillParticles(RefList& l, Obj* arr) { l.clear(); for (int i = 0; i < len(arr); i++) if (Obj* p = comp(at(arr, i), "UnityEngine.ParticleSystem")) l.add(p); }
static void psAll(RefList& l, bool play) { for (auto& r : l.v) ps(*r, play); }

// ============================================================ CH107 Zinogre Iris
struct CH107 : Port {
    Ref fxLightning, fxUseSkl2, hairNormal, hairLightning, body, cloths; bool lightning = false;
    void start() override {
        Obj* p0 = newPoint(tfm(self), "CustomShootPoint0", {0, 2.1f, 0}); Obj* p1 = newPoint(tfm(self), "CustomShootPoint1", {1.5f, 0, 0}); setExtras({p0, p1});
        Obj* cm = G<Obj*>(E, "CharacterMaterials"); Obj* mats = CH(gobj(cm), "GetComponents", "Type", typeOf("CharacterMaterial"));
        for (int i = 0; i < len(mats); i++) { Obj* m = at(mats, i); Obj* r = C(m, "GetRenderer");
            if (len(r) == 1) { std::string n = sname(at(r, 0)); if (n == "HairMesh_01_c") hairNormal = m; else if (n == "HairMesh_02_c") hairLightning = m; } else body = m; }
        cloths = compsIn(gobj(cm), "MagicaCloth.MagicaBoneCloth", false);
        for (const char* f : {"fxdemo_zinogre_003", "fxdemo_zinogre_004", "fxdemo_zinogre_005", "fxduring_zinogre_000", "fxduring_zinogre_001", "fxuse_lightbowgun_001"}) fxPreload(f, 1);
    }
    void cloth(float w) { for (int i = 0; i < len(cloths); i++) C(at(cloths, i), "set_BlendWeight", w); }
    void press(int id) override {
        if (cur() != -1 || (id != 0 && id != 1) || !keyTrig(id)) return;
        if (id == 1) {
            voice("v_ir3_skill02"); skillSE("ir3_raigeki"); setCur(id); turnToAim();
            C(extra(1), "set_localPosition", V3{1.5f * cdir(), 0, 0});
            int sub = reload(curSkill()) == 1 ? 50 : 49; endBreakFrame = frame() + F(0.3f);
            toSkl(id, F(0.25f), F(0.625f), sub); setAnimate(68, 69, 70); cloth(0);
        } else {
            voice("v_ir3_skill01"); setCur(id); turnToAim(); int sub = reload(curSkill()) == 1 ? 20 : 19;
            fxUseSkl2 = fxRetOn("fxuse_lightbowgun_001", model(), QI); endBreakFrame = frame() + F(0.333f);
            toSkl(id, F(0.13f), F(0.667f), sub); setAnimate(65, 66, 67);
        }
    }
    void logic() override {
        if (!len(skills())) return;
        if (reload(skill(0)) == 1) { if (!lightning) lightningFx(true); } else if (lightning) lightningFx(false);
    }
    void lightningFx(bool on) {
        lightning = on; Obj* cm = G<Obj*>(E, "CharacterMaterials"); C(cm, "ClearSubCharacterMaterial"); CH(cm, "SetSubCharacterMaterial", "CharacterMaterial", on ? (Obj*)hairLightning : (Obj*)hairNormal);
        if (hairLightning && hairNormal) { CH(on ? (Obj*)hairLightning : (Obj*)hairNormal, "Appear", "Callback,Single", nullptr, 0.3f); CH(on ? (Obj*)hairNormal : (Obj*)hairLightning, "Disappear", "Callback,Single", nullptr, 1.0f); }
        if (body) C(body, "UpdateEmission", on ? 2.0f : 0.0f);
        if (fxLightning) { toPool(fxLightning); fxLightning = nullptr; if (!on) fxOn("fxduring_zinogre_001", model(), QI); }
        if (on) fxLightning = fxRetOn("fxduring_zinogre_000", model(), QI);
    }
    void check() override {
        if (mainSt() != 14 || animChanged() || cur() == -1) return;
        nowFrame = frame(); int sub = subSt();
        if (sub == 49 || sub == 50) {
            if (nowFrame >= endFrame) { cloth(1); onEnd(); }
            else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; pushSkl(extra(1), 1, reload(curSkill()), 0, true); }
            else if (isSkillEventEnd && nowFrame >= endBreakFrame) brk();
        } else if (sub == 19 || sub == 20) {
            if (nowFrame >= endFrame) onEnd();
            else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; setShootDir({(float)dir(), 0, 0}); pushSkl(extra(0), 1, reload(curSkill()), 0, true); }
            else if (isSkillEventEnd && nowFrame >= endBreakFrame) brk();
        }
    }
    void brk() { if (held(3) || held(4)) endFrame = nowFrame + 1; }
    void clear() override { weaponOn(); if (alive(fxUseSkl2)) toPool(fxUseSkl2); cloth(1); isSkillEventEnd = false; gravity(false); skillEnd(true); setCur(-1); }
    bool stun(bool on) override { if (on) weaponOn(); return true; }
    void onEnd() {
        gravity(false); isSkillEventEnd = false; skillEnd(true); setCur(-1); weaponOn();
        switch (animateId() - 65) {
            case 0: case 3: dashing(false); if (held(2)) status(1, 1); else status(0, 6); break;
            case 1: case 4: dashing(false); speed(0, 0); status(0, 3); break;
            default: status(7, 0);
        }
    }
};

// ============================================================ CH091 Hunter (bowgun)
struct CH091 : Port {
    Ref sp1, sp2, sp3, sp4, weaponMesh, whipSub, chargeFx, counterFx; int ex3Loop = 0, skl1Loop = 0, enhance = 0; bool guardOn = false;
    float sklTime(int i) { return G<int>(fastBullet(skill(i), 0), "n_FIRE_SPEED") / 1000.0f; }
    void start() override {
        for (const char* f : {"fxuse_bowgun_003", "fxuse_bowgun_002", "fxuse_countershot_000", "fxuse_countershot_001"}) fxPreload(f, 1);
        Obj* kids = kidsOf(etf());
        sp1 = newPoint(tfm(self), "CustomShootPoint", {0, 0.85f, 0}); setShootTf(skill(0), 0, sp1);
        sp2 = newPoint(child(kids, "Bip Prop1", true), "CustomShootPoint2", {0, 0, 1.6f}); C(sp2, "set_localEulerAngles", V3{-90, 0, -90});
        sp3 = newPoint(tfm(self), "CustomShootPoint3", {0, 0, 0}); sp4 = newPoint(sp3, "CustomShootPoint4", {0, 0, 0});
        weaponMesh = gobj(child(kids, "WeaponMesh_c", true)); whipSub = gobj(child(kids, "WhipMesh_Sub_e", true));
        skl1Loop = F(sklTime(1)) - (F(0.167f) - 1); guardOn = false; setActive(whipSub, false);
        C(G<Obj*>(skill(1), "LastUseTimer"), "SetTime", 9999.0f);
        // enhanced skill 1 (EX slots)
        enhance = G<int>(skill(0), "EnhanceEXIndex"); static const int ids[4] = {17101, 17102, 17103, 17104};
        CH(E, "ReInitSkillStruct", "Int32,Int32,Boolean", 0, ids[enhance & 3], false);
        Obj* fb = G<Obj*>(skill(0), "FastBulletDatas");
        for (int i = 0; i < len(fb); i++) { Obj* t = at(fb, i); Obj* model_ = G<Obj*>(t, "s_MODEL"); if (!C<bool>(single("PoolManager"), "IsPreload", model_)) SH("BulletBase", "PreloadBullet", "SKILL_TABLE", t); }
        ex3Loop = F(sklTime(0)) - F(0.167f);
        float r = G<float>(fastBullet(skill(0), 0), "f_RANGE"); C(sp4, "set_localPosition", V3{r + r * 0.2f, 0, 0});
    }
    void delegates() override {
        del("SetStatusCharacterDependEvt", (void*)tr_setStatus); del("TeleportInCharacterDependEvt", (void*)tr_tpIn); del("TeleportOutCharacterDependEvt", (void*)tr_tpOut);
        del("GuardCalculateEvt", (void*)tr_guardCalc); del("GuardHurtEvt", (void*)tr_guardHurt); del("ChangeComboSkillEventEvt", (void*)tr_combo);
    }
    void tpIn() override { if (curFrame() >= 0.9f) setActive(weaponMesh, false); }
    void tpOut() override { if (animateId() != 54) { float f = curFrame(); if (f >= 0.95f) setActive(whipSub, false); else if (f >= 0.45f) setActive(whipSub, true); } }
    void analogBtn(bool on) { analog(2, on); }
    void press(int id) override {
        if (cur() == -1 && id == 1 && reload(skill(1)) == 0 && C<bool>(E, "CheckUseSkillKeyTriggerEX2", id)) {
            guardOff(); voice("v_mh2_skill01_1"); setCur(id); toSkl(id, 1, F(0.167f), 49); analogBtn(true); }
    }
    void release(int id) override {
        if (cur() != -1) return;
        if (id == 1) {
            if (reload(skill(1)) == 1 && C<bool>(E, "CheckUseSkillKeyTriggerEX2", id)) {
                guardOff(); voice("v_mh2_skill01_2"); setCur(id); shoot(1); toSkl(id, F(0.323793f), F(0.37389f), 52);
                Obj* ws = curSkill(); passive(cur(), ws, shootTf(ws, cur()), {}, Nul<int>(reload(ws))); analogBtn(false); }
        } else if (id == 0 && C<bool>(E, "CheckUseSkillKeyTriggerEX2", id)) {
            int sub = 19, trig = F(0.18207f), end = F(0.867f); endBreakFrame = frame() + F(0.36f);
            if (enhance == 1) sub = 20; else if (enhance == 2) sub = 21; else if (enhance == 3) { sub = 22; trig = end = F(0.167f); }
            voice("v_mh2_skill02"); setCur(id); shoot(1); toSkl(id, trig, end, sub);
        }
    }
    void setStatus(int m, int s) override {
        if (m != 14) return;
        Q4 q = dir() == 1 ? qbNormal() : qbReverse();
        switch (s) {
            case 19: case 20: case 21: fresh(); setAnimate(127, 127, 127); setActive(weaponMesh, true); return;
            case 22: fresh(); setAnimate(129, 129, 129); setActive(weaponMesh, true); return;
            case 23: setAnimate(130, 130, 130); chargeFx = fxRetOn("fxuse_bowgun_003", sp2, q); return;
            case 24: fxAt("fxuse_bowgun_002", pos(sp2), C<Q4>(sp2, "get_rotation")); setAnimate(131, 131, 131); return;
            case 49: setAnimate(65, 65, 65); setActive(weaponMesh, true); counterFx = fxRetAt("fxuse_countershot_000", pos(model()), q); return;
            case 50: setAnimate(66, 66, 66); return;
            case 51: setAnimate(67, 67, 67); return;
            case 52: fresh(); setAnimate(128, 128, 128); setActive(weaponMesh, true); fxOn("fxuse_countershot_001", sp2, qbNormal()); return;
        }
    }
    void clear() override { setActive(weaponMesh, false); weaponOn(); isSkillEventEnd = false; gravity(false); skillEnd(true); setCur(-1); guardOff(); }
    bool stun(bool on) override { if (on) { setActive(weaponMesh, false); weaponOn(); } return true; }
    void brk() { if (held(3) || held(4)) endFrame = nowFrame + 1; }
    void recoil(float r) { hspeed((int)lroundf((float)(walk() * dir() * -1) * r)); }
    void check() override {
        if (mainSt() != 14 || animChanged() || cur() == -1) return;
        nowFrame = frame(); int s = subSt();
        switch (s) {
            case 19: case 20: case 21:
                if (nowFrame >= endFrame) { setCur(-1); onEnd(); }
                else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; pushSkl(sp1, 1, -1, 1, true); }
                else if (isSkillEventEnd && nowFrame >= endBreakFrame) brk();
                return;
            case 22: if (nowFrame >= endFrame) { shoot(1); skillSE("mh2_tama05"); toSkl(0, ex3Loop, ex3Loop, 23); } return;
            case 23: if (nowFrame >= endFrame) {
                    if (alive(chargeFx) && C<bool>(gobj(chargeFx), "get_activeSelf")) { toPool(chargeFx); chargeFx = nullptr; }
                    endBreakFrame = frame() + F(0.28f); toSkl(0, F(0.667f), F(0.667f), 24); isSkillEventEnd = true;
                    V3 sd = shootDir(); C(sp3, "set_eulerAngles", V3{0, 0, signedAngle({1, 0}, xy(sd))}); pushSkl(sp4, 1, -1, 0, true); recoil(0.1f); }
                return;
            case 24: if (nowFrame >= endFrame) { setCur(-1); onEnd(); } else if (nowFrame >= endBreakFrame) { recoil(0); brk(); } return;
            case 49:
                if (nowFrame >= endFrame) { endBreakFrame = frame() + 1; toSkl(1, 1, skl1Loop, 50); }
                else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; Obj* ws = curSkill(); passive(cur(), ws, tfm(self), {}, Nul<int>(reload(ws))); guardOn = true; }
                return;
            case 50: if (nowFrame >= endFrame) { guardOff(); toSkl(1, 1, ignoresGravity() ? F(0.222f) : F(0.667f), 51); } else if (nowFrame >= endBreakFrame) counter(); return;
            case 51: if (nowFrame >= endFrame) onEnd(); else counter(); return;
            case 52:
                if (nowFrame >= endFrame) { endBreakFrame = frame() + F(0.83f) - F(0.37389f); toSkl(1, F(0.81576f) - F(0.37389f), F(1.133f) - F(0.37389f), 53); isSkillEventEnd = false; recoil(0.8f); if (ignoresGravity()) gravity(false); }
                else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; Obj* ws = curSkill(); pushSkl(sp2, 1, reload(ws), 1, false);
                    Obj* cc = G<Obj*>(ws, "ComboCheckDatas"); for (int i = 0; i < len(cc); i++) comboRemove(G<int>(at(cc, i), "nComboSkillID")); P(ws, "Reload_index", 0); }
                return;
            case 53:
                if (nowFrame >= endFrame) { setCur(-1); onEnd(); }
                else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; recoil(0); }
                else if (isSkillEventEnd && nowFrame >= endBreakFrame) brk();
                return;
        }
    }
    void counter() {
        if (released(8)) { if (CH<bool>(E, "CanPlayerPressSkill", "Int32,Boolean", 0, false)) { guardOff(); isSkillEventEnd = false; setCur(-1); C(E, "PlayerReleaseSkill", 0); return; } }
        else if (released(9)) { isSkillEventEnd = false; setCur(-1); C(E, "PlayerReleaseSkill", 1); return; }
        if (held(2)) { if (pressed(5)) onEnd(); } else if (held(3) || held(4) || pressed(5)) onEnd();
    }
    void onEnd() {
        gravity(false); isSkillEventEnd = false; skillEnd(true); setCur(-1); setActive(weaponMesh, false); weaponOn(); guardOff();
        if (coll().below) { dashing(false); C(E, "PlayerStopDashing"); status(0, 3); return; }
        if (ignoresGravity()) gravity(false); status(7, 0);
    }
    void combo(Obj* a) override {
        if (len(a) != 2) return; int n = unboxInt(at(a, 0)), v = unboxInt(at(a, 1));
        if (mainSt() != 11 && mainSt() != 12 && hp() > 0 && n == 0 && reload(skill(0)) != v) P(skill(0), "Reload_index", v);
    }
    void guardOff() { guardOn = false; for (int c : {1205, 1206}) removeCond(c); if (alive(counterFx) && C<bool>(gobj(counterFx), "get_activeSelf")) { toPool(counterFx); counterFx = nullptr; } }
    int guard(Obj*) override { return hp() > 0 && guardOn ? 1 : 0; }
    void guardHurt(Obj* hpp) override {
        OInt dmg = SH<OInt>("CodeStage.AntiCheat.ObscuredTypes.ObscuredInt", "op_Implicit", "Int32", 0);
        if (local()) { Obj* bm = buffs(); OInt wc = G<OInt>(G<Obj*>(curWeapon(), "weaponStatus"), "nWeaponCheck");
            const Method* cb = M(K("OrangeCharacter"), "CreateBulletByLastWSTranform", 1); Obj* act = nullptr;
            const Method* ht = M(K("RefPassiveskill"), "HurtTrigger", 4); if (ht && cb) { Klass* ak = paramClass(ht, 3); act = il2cpp_object_new(ak); intptr_t mp = (intptr_t)cb; invk(M(ak, ".ctor", 2), act, "Action", (Obj*)E, &mp); }
            invk(ht, G<Obj*>(E, "tRefPassiveskill"), "HurtTrigger", &dmg, wc, &bm, act); }
        P(hpp, "dmg", dmg);
    }
};

// ============================================================ CH092 Hunter (katana)
struct CH092 : Port {
    bool inSkill = false, fx1 = false, fx2 = false; Ref weaponMesh, ropeMesh, link0, link1, fxUse, timer0; V3 startPos{}; V2 vel{}; int guardCount = 0;
    void start() override {
        Obj* ws0 = skill(0); Obj* ws1 = skill(1);
        int l0 = G<int>(G<Obj*>(ws0, "BulletData"), "n_LINK_SKILL");
        if (l0) if (Obj* t = skillTable(l0)) { link0 = t; recalc(link0); std::string m = str(G<Obj*>(link0, "s_MODEL")); poolBase("BulletBase", ("prefab/bullet/" + m).c_str(), m.c_str(), 5); }
        int l1 = G<int>(G<Obj*>(ws1, "BulletData"), "n_LINK_SKILL");
        if (l1) if (Obj* t = skillTable(l1)) { link1 = t; recalc(link1); std::string m = str(G<Obj*>(link1, "s_MODEL"));
            Obj* g = il2cpp_object_new(K("UnityEngine.GameObject")); invk(M(K("UnityEngine.GameObject"), ".ctor", 0), g, "GameObject");
            Obj* cb = CH(g, "AddComponent", "Type", typeOf("CollideBullet")); C(g, "set_name", m.c_str()); C(g, "set_layer", G<int>(single("OrangeLayerManager"), "BulletLayer"));
            invk(gen(M(K("PoolManager"), "CreatePoolBaseLocal", 3, ",String,Int32"), {"CollideBullet"}), single("PoolManager"), "CreatePoolBaseLocal", cb, m.c_str(), 5); }
        Obj* kids = kidsOf(etf());
        setExtras({child(kids, "L WeaponPoint", true), child(kids, "R WeaponPoint", true)});
        weaponMesh = comp(child(kids, "SaberMesh_m", true), "UnityEngine.SkinnedMeshRenderer"); rend(weaponMesh, true);
        ropeMesh = comp(child(kids, "RopeMesh_e", true), "UnityEngine.SkinnedMeshRenderer"); rend(ropeMesh, false);
        if (Obj* f = child(kids, "fxuse_skill", true)) fxUse = comp(f, "UnityEngine.ParticleSystem");
        C(E, "CDSkill", 1); timer0 = SH("OrangeTimerManager", "GetTimer", "TimerMode", 1);
        for (const char* f : {"fxuse_soaringkick_000", "fxuse_soaringkick_001", "fxuse_soaringkick_002", "fxhit_spiritslash_000", "fxuse_spiritslash_000", "fxuse_spiritslash_001", "fxuse_spiritslash_002"}) fxPreload(f, 5);
    }
    bool extraInit() override { if (psPlaying(fxUse)) C(fxUse, "Stop"); return true; }
    void delegates() override {
        del("AnimationEndCharacterDependEvt", (void*)tr_animEnd); del("SetStatusCharacterDependEvt", (void*)tr_setStatus); del("CheckSkillLockDirectionEvt", (void*)tr_lockDir);
        del("StageTeleportOutCharacterDependEvt", (void*)tr_stTpOut); del("GuardCalculateEvt", (void*)tr_guardCalc); del("GuardHurtEvt", (void*)tr_guardHurt);
    }
    void clear() override { if (cur() == 0 || cur() == 1) { skillEnd(true); if (cur() == 0 && !G<bool>(bc(), "bIsEnd")) toPool(bc()); toIdle(); } setCur(-1); }
    void check() override { if (!animChanged()) update(); }
    void press(int id) override { if ((id == 0 || id == 1) && cur() != id && keyTrig(id)) { if (id) use1(id); else use0(id); } }
    void setStatus(int m, int s) override {
        if ((m != 14 || subSt() != 19) && psPlaying(fxUse)) C(fxUse, "Stop");
        if (m == 12) { if (s == 0) weapon(-3); else if (s == 1) weapon(-2); return; }
        if (m != 14) return;
        switch (s) {
            case 19: animSpeed(4); animId(65); break;
            case 20: bullet(skill(0)); break;
            case 22: animId(66); break;
            case 49: bullet(skill(1)); if (fxUse && !psPlaying(fxUse)) C(fxUse, "Play"); animId(67); break;
            case 50: animSpeed(2); speed(0, 0); animId(68); break;
            case 51: animSpeed(2); gravity(false); speed(0, jump()); animId(69); break;
            case 52: skillSE("mh1_hisyo02"); animSpeed(1); gravityMul(4); animId(70); break;
        }
    }
    void animEnd(int m, int s) override {
        if (m == 11) { if (s == 0) weapon(0); return; }
        if (m != 14) return;
        if (s == 22) toIdle(); else if (s == 50) { rend(ropeMesh, false); status(14, 51); } else if (s == 52) toIdle();
    }
    bool bullet(Obj* ws) override {
        fresh(); if (mainSt() != 14) return true; int s = subSt();
        if (s == 20 || s == 49) {
            colliderSet(fastBullet(ws, 0), ws);
            P(bc(), "HitCallback", s == 49 ? mkdel(K("CallbackDefs.CallbackObj"), self, (void*)tr_hit0) : (Obj*)nullptr);
            passive(s == 20 ? 0 : 1, ws, extra(0)); skillCD(ws);
        } else if (s == 52) pushDetail(link1, G<Obj*>(ws, "weaponStatus"), model(), G<int>(ws, "SkillLV"));
        return true;
    }
    void lockDir() override { int s = subSt(); if ((s < 19 || s > 22) && (s < 49 || s > 52)) setCdir(-cdir()); }
    void stTpOut() override { rend(ropeMesh, false); }
    int guard(Obj*) override { int s = subSt(); return hp() > 0 && mainSt() == 14 && (s == 19 || s == 20 || s == 21) ? 1 : 0; }
    void guardHurt(Obj*) override {
        if (local() && mainSt() == 14 && subSt() == 20 && guardCount == 0) { guardCount++; Obj* ws = skill(0); pushDetail(link0, G<Obj*>(ws, "weaponStatus"), aimT(), G<int>(ws, "SkillLV")); }
    }
    void update() {
        if (mainSt() != 14) return; int s = subSt();
        switch (s) {
            case 19:
                if (fx1 && curFrame() > 0.28f) { fx1 = false; fxAt("fxuse_spiritslash_000", pos(model()) + V3{0, 0.67f, 0}, qNormal()); }
                if (fx2 && curFrame() > 0.5f) { fx2 = false; fxAt("fxuse_spiritslash_001", pos(model()) + V3{0, 0.67f, 0}, qNormal()); }
                else if (curFrame() > 0.55f) { vel = {(float)dash() * 4 * dir(), 0}; startPos = aimPos(); fxOn("fxuse_spiritslash_002", model(), qNormal()); animSpeed(1); speed((int)vel.x, (int)vel.y); status(14, 20); }
                return;
            case 20:
                if (dist(xy(startPos), xy(aimPos())) > G<float>(G<Obj*>(skill(0), "BulletData"), "f_DISTANCE") || C<int64_t>(G<Obj*>(skill(0), "LastUseTimer"), "GetMillisecond") > 500) {
                    C(timer0, "TimerStart"); toPool(bc()); speed(walk() * dir(), 0); status(14, 21); }
                return;
            case 21:
                if (cancel(0)) { setCdir(-cdir()); shoot(0); toIdle(); }
                else if (C<int64_t>(timer0, "GetMillisecond") < 500) speed((int)lroundf((float)(walk() - walk() / 500 * C<int64_t>(timer0, "GetMillisecond"))) * dir(), 0);
                else { gravity(false); speed(0, 0); setCdir(-cdir()); shoot(0); status(14, 22); }
                return;
            case 22: if (curFrame() > 1) toIdle(); else if (cancel(0)) toIdle(); return;
            case 49:
                if (dist(xy(startPos), xy(aimPos())) > G<float>(G<Obj*>(skill(1), "BulletData"), "f_DISTANCE") || C<int64_t>(G<Obj*>(skill(1), "LastUseTimer"), "GetMillisecond") > 500) {
                    rend(ropeMesh, false); if (!coll().below) speed(dir() * walk(), 0); else speed(0, 0); toPool(bc()); toIdle(); }
                return;
            case 50: if (curFrame() > 1) status(14, 51); return;
            case 51:
                if (curFrame() > 1) status(14, 52);
                else if (curFrame() > 0.3f) { int y = G<std::array<int, 3>>(E, "Velocity")[1];
                    if ((float)y > jump() * 0.2f) { animSpeed(0.8f); speed(0, (int)(jump() * 0.2f)); } else if (y < 0) speed(0, 0); }
                return;
            case 52:
                if (curFrame() > 1) toIdle();
                else if (inSkill && curFrame() > 0.2f) { inSkill = false; fxAt("fxuse_soaringkick_000", pos(model()) + V3{(float)dir(), -1, 0}, qNormal()); fxAt("fxuse_soaringkick_001", pos(model()) + V3{(float)dir(), 0, 0}, qNormal()); bullet(skill(1)); }
                else if (cancel(1) && curFrame() > 0.3f) toIdle();
                return;
        }
    }
    void use0(int id) {
        inSkill = true; setCur(id); skillEnd(false); speed(0, 0); shoot(1); gravity(true); weapon(1); guardCount = 0; fx1 = fx2 = true;
        voice("v_mh1_skill01"); skillSE("mh1_iai01"); C(E, "PlayerStopDashing"); status(14, 19);
    }
    void use1(int id) {
        inSkill = true; setCur(id); skillEnd(false); C(E, "PlayerStopDashing"); speed(0, 0); shoot(1); weapon(2); gravity(true); voice("v_mh1_skill02"); turnToAim();
        Obj* tgt = G<Obj*>(G<Obj*>(E, "PlayerAutoAimSystem"), "AutoAimTarget");
        if (tgt) { V2 d = norm(xy(G<V3>(tgt, "AimPosition") - aimPos())); vel = {d.x * dash() * 4.0f, d.y * dash() * 4.0f}; int n = sgn(vel.x); if (n != dir() && n != 0) setDir(n); }
        else vel = {(float)cdir() * dash() * 4.0f, 0};
        startPos = aimPos(); speed((int)vel.x, (int)vel.y); status(14, 49);
    }
    void hit(Obj*, int) override {   // flying kick hit
        Obj* b = bc(); Obj* tgt = G<Obj*>(b, "HitTarget"); if (!alive(tgt) || G<bool>(E, "UsingVehicle")) return;
        Obj* sop = comp(tfm(tgt), "StageObjParam"); if (!alive(sop)) return; Obj* sob = G<Obj*>(sop, "tLinkSOB"); if (!alive(sob) || !isA(sob, "EnemyControllerBase")) return;
        toPool(b); P(b, "HitCallback", (Obj*)nullptr); status(14, 50); fxAt("fxuse_soaringkick_002", pos(model()) + V3{dir() * 1.5f, 1, 0}, qNormal());
    }
    bool cancel(int id) { return anyHeld() && !held(id ? 9 : 8); }
    void toIdle(bool crouch = false) {
        skillEnd(true); dashing(false); gravity(false); gravityMul(1); animSpeed(1); inSkill = false; weapon(0);
        if (crouch) { if (held(2)) status(1, 1); else status(0, 6); } else if (coll().below) status(0, 3); else status(7, 0);
    }
    void weapon(int style) {
        bool idx = weaponIdx();
        switch (style) {
            case -3: if (idx) { weaponOff(0.01f); handMesh(true); } rend(weaponMesh, false); rend(ropeMesh, true); break;
            case -2: if (idx) { weaponOff(0.01f); handMesh(true); } rend(weaponMesh, false); rend(ropeMesh, false); break;
            case -1: if (idx) { weaponOff(0.01f); handMesh(true); } rend(weaponMesh, true); rend(ropeMesh, false); break;
            case 1: case 2: if (idx) weaponOff(0.01f); rend(weaponMesh, true); rend(ropeMesh, false); break;
            default: if (idx) weaponOn(); rend(weaponMesh, false); rend(ropeMesh, false);
        }
    }
};

// ============================================================ CH093 Rathalos Armor X
struct CH093 : Port {
    enum { TP_IN, TP_OUT, NORMAL, TTS, FIRE };
    bool shooting = false, colliderSet_ = false, pauseStarted = false, online = true; int lastVel[3] = {0, 0, 0};
    Ref link0, buster, saber, backSaber; float dashMul = 2;
    int ttsMove, ttsSwing1, ttsHit1, ttsSwing2, ttsHit2, ttsBreak, ttsFinish, ttsPause;
    void timings() {
        online = g_mhrOnlineTTS;
        if (online) { dashMul = 2; ttsMove = F(0.35f); ttsSwing1 = F(0.3f); ttsHit1 = F(0.1); ttsSwing2 = F(0.28f); ttsHit2 = F(0.1f); ttsBreak = F(0.2f); ttsFinish = F(0.65f); ttsPause = F(0.3f); }
        else { dashMul = 1.5f; ttsMove = F(0.3f); ttsSwing1 = F(0.35f); ttsHit1 = F(0.1); ttsSwing2 = F(0.55f); ttsHit2 = F(0.1f); ttsBreak = F(0.2f); ttsFinish = F(0.65f); ttsPause = F(0.15f); }
    }
    void start() override {
        timings(); Obj* kids = kidsOf(etf());
        setExtras({child(kids, "L WeaponPoint", true), child(kids, "R WeaponPoint", true), child(kids, "Bip R UpperArm", true)});
        swapClips();
        buster = comp(child(kids, "BusterMesh_m", true), "UnityEngine.SkinnedMeshRenderer");
        saber = comp(child(kids, "SaberMesh_m", true), "UnityEngine.SkinnedMeshRenderer");
        backSaber = comp(child(kids, "BackSaberMesh_m", true), "UnityEngine.SkinnedMeshRenderer");
        Obj* b = bc(); Obj* mine = mkdel(K("CallbackDefs.CallbackObj"), self, (void*)tr_hit0); Obj* old = G<Obj*>(b, "HitCallback");
        P(b, "HitCallback", old ? SH("System.Delegate", "Combine", "Delegate,Delegate", old, mine) : mine);
        for (const char* f : {"fxuse_chargecut_000", "fxuse_chargecut_001", "fxuse_chargecut_002", "fxuse_dragonslash_000"}) fxPreload(f, 2);
        weapon(TP_IN);
        int l = G<int>(G<Obj*>(skill(0), "BulletData"), "n_LINK_SKILL"); if (l) if (Obj* t = skillTable(l)) { link0 = t; recalc(link0); }
        P(E, "teleportInVoicePlayed", true);
    }
    // as the PC plugin's UpdateUniqueMotion: put his own clips (buster shot = skill 2 part 1, login, win...) straight into the animator
    void swapClips() {
        Obj* an = G<Obj*>(G<Obj*>(E, "Animator"), "_animator"); Obj* ctl = an ? C(an, "get_runtimeAnimatorController") : nullptr;
        const Method* get = gen(M(K("AssetsBundleManager"), "GetAssstSync", 2), {"UnityEngine.AnimationClip"}); Obj* abm = single("AssetsBundleManager");
        if (!ctl || !get || !abm) { L("port: Rathalos clips not swapped (animator %d, loader %d)", ctl != nullptr, get != nullptr); return; }
        std::string bundle = "model/animation/character/" + str(G<Obj*>(G<Obj*>(E, "CharacterData"), "s_MODEL")); int n = 0;
        for (size_t i = 0; i < def->uSrc.size(); i++) { Obj* clip = out<Obj*>(invk(get, abm, "GetAssstSync", bundle.c_str(), def->uDst[i]));
            if (!clip) { L("port: Rathalos clip %s missing in %s", def->uDst[i], bundle.c_str()); continue; } CH(ctl, "set_Item", "String,AnimationClip", def->uSrc[i], clip); n++; }
        C(an, "set_runtimeAnimatorController", ctl); L("port: Rathalos clips swapped: %d of %zu", n, def->uSrc.size()); }
    void delegates() override {
        del("SetStatusCharacterDependEvt", (void*)tr_setStatus); del("AnimationEndCharacterDependEvt", (void*)tr_animEnd); del("ChangeComboSkillEventEvt", (void*)tr_combo);
        del("StageTeleportOutCharacterDependEvt", (void*)tr_stTpOut); del("StageTeleportInCharacterDependEvt", (void*)tr_stTpIn); del("PlayTeleportOutEffectEvt", (void*)tr_tpOutFx);
    }
    void animEnd(int m, int s) override { if (m == 11 && s == 0) weapon(NORMAL); }
    void setStatus(int m, int s) override { if (m == 12 && s == 1) weapon(TP_IN); }
    void combo(Obj* a) override { if (len(a) != 2) return; int n = unboxInt(at(a, 0)), v = unboxInt(at(a, 1)); if (mainSt() != 11 && mainSt() != 12 && hp() > 0 && n == 0 && reload(skill(0)) != v) P(skill(0), "Reload_index", v); }
    void press(int id) override { if (cur() == -1 && id == 0 && keyTrig(id)) use0(); }
    void release(int id) override { if (cur() == -1 && id == 1 && keyTrig(id)) use1(); }
    void stTpIn() override { after(0.6f, [this] { weapon(NORMAL); }); }
    void stTpOut() override { after(0.6f, [this] { weapon(TP_OUT); }); }
    void tpOutFx() override { after(0.2f, [this] { weapon(TP_OUT); }); }
    Q4 faceQ() { return shootDir().x > 0 ? qNormal() : qReversed(); }
    V3 hitFxPos() { return pos(etf()) + V3{1.5f * dir(), 0, 0}; }
    void step(int nextBreak, int trig, int end, int sub) { endBreakFrame = frame() + nextBreak; toNext(trig, end, sub); }
    void phase(std::function<void()> next, bool endOk) {
        if (endOk) next(); else if (!isSkillEventEnd && nowFrame >= skillEventFrame) isSkillEventEnd = true; else if (isSkillEventEnd && nowFrame >= endBreakFrame) breakFrame(); }
    void check() override {
        if (mainSt() != 14) { if (cur() == 1 && C<bool>(E, "CheckSkillEndByShootTimer")) weapon(NORMAL); return; }
        if (animChanged() || cur() == -1) return;
        nowFrame = frame(); int s = subSt(); if (online != g_mhrOnlineTTS) timings(); bool done = nowFrame >= endFrame;
        switch (s) {
            case 19: phase([&] { step(ttsSwing1, 0, ttsSwing1, 20); if (!online) speed((int)lroundf((float)cdir() * walk() * dashMul), 0); }, done); return;
            case 20: phase([&] { step(ttsHit1, 0, ttsHit1, 21); fxAt("fxuse_chargecut_001", hitFxPos(), faceQ()); if (online) speed((int)lroundf((float)cdir() * walk() * dashMul), 0); collider(true); }, done); return;
            case 21: phase([&] { step(ttsSwing2, 0, ttsSwing2, 22); collider(false); }, done); return;
            case 22: phase([&] { step(ttsHit2, 0, ttsHit2, 23); fxAt("fxuse_chargecut_002", hitFxPos(), faceQ()); speed(0, 0); collider(true, true); }, done); return;
            case 23: phase([&] { if (online) endBreakFrame = frame() + ttsBreak; toNext(0, ttsFinish, 24); collider(false); }, done); return;
            case 24: phase([&] { onEnd(); }, done || (online ? (!inGround() && nowFrame >= endBreakFrame) : !inGround())); return;
            case 49: if (done) onEnd(); else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { fireRing(); isSkillEventEnd = true; } else if (isSkillEventEnd && nowFrame >= endBreakFrame) breakFrame(); return;
        }
    }
    void onEnd() {
        if (ignoresGravity()) gravity(false); isSkillEventEnd = false; skillEnd(true); setCur(-1); animSpeed(1); weapon(NORMAL);
        int a = animateId();
        if (a != 65 && a != 127) { if (inGround()) { dashing(false); speed(0, 0); status(0, 3); } else status(7, 0); }
        else { dashing(false); if (held(2)) status(1, 1); else status(0, 6); }
    }
    void clear() override { if (shooting) { C(E, "CancelBusterChargeAtk"); shooting = false; } skillEnd(true); setCur(-1); weapon(NORMAL); collider(false); }
    bool stun(bool) override { return true; }
    void use0() {
        weapon(TTS); gravity(true); dashing(true); Obj* ws = skill(0); passive(0, ws, extra(0)); skillCD(ws);
        endBreakFrame = frame() + ttsMove; toSkl(0, 0, 1, 19); animId(65);
        voice("v_xm_skill01"); skillSE("xm_tame01"); fxAt("fxuse_chargecut_000", pos(etf()), faceQ());
    }
    void collider(bool on, bool second = false) {
        if (on) { if (colliderSet_) return; Obj* ws = curSkill(); colliderSet(second && link0 ? (Obj*)link0 : G<Obj*>(ws, "BulletData"), ws); colliderSet_ = true; }
        else { toPool(bc()); colliderSet_ = false; pauseStarted = false; }
    }
    void hit(Obj*, int) override { hitPause(0.15f); }
    void hitPause(float t) {
        if (pauseStarted) return; endFrame += ttsPause; endBreakFrame += ttsPause; pauseStarted = true;
        auto v = G<std::array<int, 3>>(E, "Velocity"); lastVel[0] = v[0]; lastVel[1] = v[1]; speed(0, 0); animSpeed(0);
        after(t, [this] { animSpeed(1); speed(lastVel[0], lastVel[1]); });
    }
    bool combo1() { Obj* cc = G<Obj*>(skill(1), "ComboCheckDatas"); return len(cc) && C<bool>(at(cc, 0), "CheckHasAllBuff", buffs()); }
    void use1() {
        Obj* ws = skill(1); setCur(1); weapon(FIRE);
        if (!combo1()) {
            shoot(3); C(E, "StartShootTimer"); C(G<Obj*>(E, "Animator"), "SetAnimatorEquip", 1); shooting = true;
            aimLog("Rathalos shot", shootDir()); pushDetail(G<Obj*>(ws, "BulletData"), G<Obj*>(ws, "weaponStatus"), extra(0), G<int>(ws, "SkillLV"), shotDir(shootDir()));
            comboRemove(tid(fastBullet(ws, 0))); comboTrigger(tid(fastBullet(skill(0), 0))); passive(1, ws, extra(0)); voice("v_xm_skill02_1");
        } else {
            gravity(true); turnToAim(); fxOn("fxuse_dragonslash_000", etf(), qNormal()); setAnimate(66, 66, 66); voice("v_xm_skill02_2");
            endBreakFrame = frame() + F(0.5f); toSkl(1, F(0.4f), F(0.75f), 49);
        }
    }
    void fireRing() {
        shoot(0); Obj* ws = skill(1); Obj* t = fastBullet(ws, reload(ws)); aimLog("Rathalos fire ring", V3{(float)dir(), 0, 0});
        pushDetail(t, G<Obj*>(ws, "weaponStatus"), extra(0), G<int>(ws, "SkillLV"), Nul<V3>(V3{(float)dir(), 0, 0})); skillCD(ws); passive(1, ws, extra(0)); comboRemove(tid(t));
    }
    Obj* weaponObj() { return at(G<Obj*>(E, "PlayerWeapons"), G<int>(E, "WeaponCurrent")); }
    void weapon(int st) {
        auto off = [&] { CH(E, "DisableWeaponMesh", "WeaponStruct,Single", weaponObj(), -1.0f); };
        switch (st) {
            case TP_IN: off(); rend(buster, true); rend(backSaber, true); rend(saber, false); handMesh(false); break;
            case TP_OUT: off(); rend(buster, false); rend(backSaber, false); rend(saber, false); handMesh(false); break;
            case TTS: off(); rend(buster, false); rend(backSaber, false); rend(saber, true); break;
            case FIRE: off(); if (!combo1()) { rend(buster, true); rend(backSaber, true); rend(saber, false); handMesh(false); } else { rend(buster, false); rend(backSaber, false); rend(saber, true); } break;
            case NORMAL: CH(E, "EnableWeaponMesh", "WeaponStruct,Callback,Single", weaponObj(), nullptr, -1.0f); rend(buster, false); rend(backSaber, true); rend(saber, false); break;
        }
    }
};

// ============================================================ CH106 Crimson Valstrax Zero (+ its laser)
struct CH106 : Port {
    bool inSkill = false, redBalls = false, syncDone = false; RefList windBursts, redBallFx, windFires; Ref breathMain, fxUse0, rushTarget, rushBullet;
    V3 skl0Dir{}, startPos{}, syncDir{}; V2 vel{}; int lockDir_ = 0;
    // laser sweep (the PC plugin's ValstraLaser_BeamBullet)
    Ref sub, sector; float t0 = 0, dur = 0, a0 = 0, aOld = 0; int sweepDir = 1;
    void start() override {
        Obj* kids = kidsOf(etf());
        setExtras({child(kids, "L WeaponPoint", true), child(kids, "R WeaponPoint", true), child(kids, "Bip R UpperArm", true)});
        fillParticles(windBursts, children(kids, "fxdemo_valstrax_burst", true));
        breathMain = comp(child(kids, "fxuse_dragonbreath_main", true), "UnityEngine.ParticleSystem");
        fillParticles(redBallFx, children(kids, "fxuse_valstraxlaser_001", true)); psAll(redBallFx, false);
        fillParticles(windFires, children(kids, "fxuse_dragonbreath_000_(work)", true));
        poolBase("BeamBullet", "prefab/bullet/p_valstraxlaser_000_01", "p_valstraxlaser_000_01", 4); fxPreload("fxuse_valstraxlaser_000", 4);
    }
    void delegates() override {
        del("AnimationEndCharacterDependEvt", (void*)tr_animEnd); del("SetStatusCharacterDependEvt", (void*)tr_setStatus); del("CheckSkillLockDirectionEvt", (void*)tr_lockDir);
        del("StageTeleportOutCharacterDependEvt", (void*)tr_stTpOut); del("StageTeleportInCharacterDependEvt", (void*)tr_stTpIn);
    }
    bool rush(Obj* b) override { rushBullet = b; if (G<bool>(E, "UsingVehicle")) { toPool(rushBullet); rushBullet = nullptr; } return true; }
    bool sync(V3 d, Obj* t) override {
        if (G<bool>(E, "UsingVehicle")) { toPool(rushBullet); rushBullet = nullptr; rushTarget = nullptr; return true; }
        syncDone = true; syncDir = d; rushTarget = t;
        if (mainSt() == 14 && subSt() == 49) { V2 n = norm(xy(syncDir)); vel = {n.x * dash() * 4.0f, n.y * dash() * 4.0f}; skl1Dir(vel.x); }
        return true; }
    void clear() override { if (cur() == 0) { skillEnd(true); psAll(redBallFx, false); toPool(fxUse0); fxUse0 = nullptr; skip0(); } else if (cur() == 1) { skillEnd(true); dropRush(); burst(false); skip1(); } setCur(-1); }
    void check() override { if (animChanged()) return; if (local()) analog(2, true); update(); }
    void release(int id) override { if (cur() != -1) return; if (id == 1 && keyTrig(id)) use1(id); else if (id == 0 && keyTrig(id)) use0(id); }
    void setStatus(int m, int s) override {
        if (m == 12) { if (s == 0) { burst(true, true); weapon(-3); } else if (s == 1) weapon(-2); return; }
        if (m != 14) return;
        static const int anim[9] = {65, 68, 71, 66, 69, 72, 67, 70, 73}; static const float spd[9] = {2, 2, 2, 1, 1, 1, 2.25f, 2.25f, 2.25f};
        if (s >= 19 && s <= 27) { if (s == 20 || s == 23 || s == 26) gravity(true); animId(anim[s - 19]); animSpeed(spd[s - 19]); return; }
        if (s == 49) { gravity(true); animId(74); animSpeed(2); }
        else if (s == 50) { gravity(true); animId(75); animSpeed(1); speed((int)vel.x, (int)vel.y); rot(v3(vel)); }
        else if (s == 51) { gravity(false); rot({(float)dir(), 0, 0}); Coll c = coll(); if (c.below || c.jsbBelow) { speed(0, 0); animId(76); } else animId(77); animSpeed(1); }
    }
    void animEnd(int m, int s) override {
        if (m == 11) { if (s == 0) burst(false); return; }
        if (m != 14 || s <= 26) return;
        if (s == 27) { toIdle(true); return; }
        if (s == 49 && local()) { bullet(skill(1)); V2 n = norm(vel); vel = {n.x * dash() * 4.0f, n.y * dash() * 4.0f}; skl1Dir(vel.x); status(14, 50); }
        else if (s == 51) { speed(0, 0); toIdle(); }
    }
    bool bullet(Obj* ws) override {
        fresh(); if (mainSt() != 14) return true; int s = subSt();
        if (s >= 19 && s <= 21) { aimLog("Valstrax shot fired", skl0Dir); pushDetail(G<Obj*>(ws, "BulletData"), G<Obj*>(ws, "weaponStatus"), extra(1), G<int>(ws, "SkillLV"), shotDir(skl0Dir)); passive(0, ws, shootTf(ws)); skillCD(ws); }
        else if (s == 49) { pushDetail(G<Obj*>(ws, "BulletData"), G<Obj*>(ws, "weaponStatus"), aimT(), G<int>(ws, "SkillLV"), Nul<V3>(v3(vel))); passiveT(1, G<Obj*>(ws, "BulletData"), ws, shootTf(ws)); skillCD(ws); }
        return true; }
    bool beamStartTurn() { if (mainSt() == 14) { int s = subSt(); if (s >= 22 && s <= 24) { psAll(redBallFx, false); status(14, s + 3); return true; } } return false; }
    void lockDir() override { int s = subSt(); if (s < 19 || s > 27) setCdir(-cdir()); else if (lockDir_) setCdir(lockDir_); else setCdir(-cdir()); }
    void stTpOut() override { burst(false); psAll(windFires, false); }
    void stTpIn() override { psAll(windFires, true); }
    void update() {
        if (mainSt() != 14) { dropRush(); return; }
        int s = subSt();
        if (s >= 19 && s <= 21) { if (curFrame() > 1 && inSkill) { inSkill = false; bullet(skill(0)); status(14, s + 3); } else if (redBalls && curFrame() > 0.7f) { redBalls = false; psAll(redBallFx, true); } return; }
        if (s >= 22 && s <= 24) return;
        if (s >= 25 && s <= 27) { if (curFrame() > 1) toIdle(s == 27); else if (cancel(0) && curFrame() > 0.65f) skip0(); return; }
        if (s == 49) { if (curFrame() > 1) { bool go = local() || syncDone; if (!local() && syncDone) syncDone = false;
                if (go) { bullet(skill(1)); V2 n = norm(vel); vel = {n.x * dash() * 4.0f, n.y * dash() * 4.0f}; skl1Dir(vel.x); status(14, 50); } } return; }
        if (s == 50) {
            Obj* ws = skill(1); bool stop = dist(xy(startPos), xy(aimPos())) > G<float>(G<Obj*>(ws, "BulletData"), "f_DISTANCE") || C<int64_t>(G<Obj*>(ws, "LastUseTimer"), "GetMillisecond") > 500;
            if (!stop && alive(rushTarget)) { auto v = G<std::array<int, 3>>(E, "Velocity"); float m = sqrtf((float)v[0] * v[0] + (float)v[1] * v[1] + (float)v[2] * v[2]) * 0.001f * frameLen();
                if (dist(xy(aimPos()), xy(G<V3>(rushTarget, "AimPosition"))) < m * 1.5f) stop = true; }
            if (stop) { if (!coll().below) speed(dir() * dash(), 0); else speed(0, 0); burst(false); status(14, 51); }
            return; }
        if (s == 51) { if (curFrame() > 1) { dropRush(); toIdle(); } else if (curFrame() > 0.45f) { Coll c = coll(); if (cancel(1) || c.below || c.jsbBelow) { dropRush(); skip1(); } } }
    }
    void use0(int id) {
        voice("v_zm_skill01"); skillSE("zm_kakuyou"); inSkill = true; redBalls = true; setCur(id); skillEnd(false); C(E, "PlayerStopDashing"); speed(0, 0); shoot(1); weapon(1);
        if (G<bool>(E, "UseAutoAim")) turnToAim();
        skl0Dir = shootDir(); aimLog("Valstrax shot start", skl0Dir); lockDir_ = cdir(); skl1Dir(skl0Dir.x);
        fxUse0 = fxRetAt("fxuse_valstraxlaser_000", pos(aimT()) + V3{0.2f * dir(), 0, 0}, QI);
        if (mainSt() == 1) status(14, 21); else if (coll().below) status(14, 19); else status(14, 20);
    }
    void skip0() { int s = subSt(); toIdle(s == 21 || s == 24 || s == 27); }
    void use1(int id) {
        voice("v_zm_skill02"); skillSE("zm_dash"); inSkill = true; setCur(id); skillEnd(false); C(E, "PlayerStopDashing"); speed(0, 0); shoot(1); weapon(2); syncDone = false;
        if (local()) { Obj* tgt = G<bool>(E, "UseAutoAim") ? G<Obj*>(G<Obj*>(E, "PlayerAutoAimSystem"), "AutoAimTarget") : nullptr;
            V2 d; if (tgt) { turnToAim(); rushTarget = tgt; d = norm(xy(G<V3>(tgt, "AimPosition") - aimPos())); } else { rushTarget = nullptr; d = norm(xy(shootDir())); }
            vel = {d.x * dash() * 4.0f, d.y * dash() * 4.0f}; skl1Dir(vel.x); }
        burst(true); startPos = aimPos(); status(14, 49);
    }
    void skl1Dir(float x) { if (fabsf(x) > 0.05f) { int n = sgn(x); if (n != dir()) setDir(n); } }
    void rot(V3 d) { V2 ref_ = {cdir() == -1 ? -1.0f : 1.0f, 0}; float a = angle(xy(d), ref_); if (d.y < 0) a = -a; Obj* m = model(); V3 e = C<V3>(m, "get_localEulerAngles"); C(m, "set_localEulerAngles", V3{e.x, e.y, a}); }
    void skip1() { speed(0, 0); burst(false); rot({(float)dir(), 0, 0}); toIdle(); }
    bool cancel(int id) {
        if (id == 0) { int s = subSt(); if (mainSt() == 14 && (s == 21 || s == 24 || s == 27)) return anyHeld() && !held(8) && !held(2); return anyHeld() && !held(8); }
        return anyHeld() && !held(9); }
    void dropRush() { if (alive(rushBullet)) toPool(rushBullet); rushBullet = nullptr; }
    void toIdle(bool crouch = false) {
        skillEnd(true); dashing(false); gravity(false); gravityMul(1); animSpeed(1); inSkill = false; rushTarget = nullptr; dropRush(); weapon(0);
        if (crouch) { if (held(2)) status(1, 1); else status(0, 6); } else if (coll().below) status(0, 3); else status(7, 0);
    }
    void weapon(int style) { if (!weaponIdx()) return; if (style == 0) weaponOn(); else weaponOff(0.01f); }
    void burst(bool on, bool teleportPose = false) { for (auto& r : windBursts.v) { ps(*r, on); if (!teleportPose) ps(breathMain, on); } }
    // ---- laser
    void subBeam(Obj* beam) {
        int link = G<int>(G<Obj*>(beam, "BulletData"), "n_LINK_SKILL"); if (!link) return;
        Ref t; t = skillTable(link); if (!t) return; recalc(t);
        if (!preloaded("p_valstraxlaser_000_01")) { L("mhr: second laser not loaded"); return; }
        Obj* b = poolGet("BeamBullet", "p_valstraxlaser_000_01"); if (!b) return;
        Obj* ws = skill(0); CH(b, "UpdateBulletData", "SKILL_TABLE,String,Int32,Int32,Int32", (Obj*)t, G<Obj*>(beam, "Owner"), 0, 0, 1);
        CH(b, "SetBulletAtk", "WeaponStatus", G<Obj*>(ws, "weaponStatus"), C(buffs(), "get_sBuffStatus"), nullptr);
        P(b, "BulletLevel", G<int>(beam, "BulletLevel")); P(b, "isSubBullet", true);
        Obj* bt = G<Obj*>(beam, "_transform"); C(tfm(b), "SetPositionAndRotation", pos(bt), QI);
        CH(b, "Active", "Vector3,Vector3,LayerMask,IAimTarget", pos(bt), G<V3>(beam, "Direction"), G<int>(beam, "TargetMask"), nullptr);
        sub = b; t0 = now(); dur = (float)(G<int64_t>(b, "_duration") - 50) * 0.001f; if (dur < 0.05f) dur = 0.05f;
        float z = C<V3>(tfm(b), "get_localEulerAngles").z; a0 = z; Obj* owner = E;
        if (z == 270) { if (G<int>(owner, "direction") == 1) a0 = z - 360; } else if (z > 270) a0 = z - 360;
        sweepDir = (z < 90 || z > 270) ? 1 : -1; aOld = z; sector = nullptr;
        Obj* kids = kidsOf(tfm(b)); for (int i = 0; i < len(kids); i++) if (sname(at(kids, i)) == "ExtraCollider") { sector = comp(at(kids, i), "CH048_BeamSectorCollider"); break; }
        Obj* box = G<Obj*>(b, "_hitCollider"); if (alive(sector) && box) C(sector, "Active", b, C<V2>(box, "get_size").x);
        L("mhr: laser turns from %.0f", a0);
    }
    void logic() override {
        if (!sub) return;
        if (!alive(sub) || G<bool>(sub, "IsDestroy")) { sub = nullptr; sector = nullptr; return; }
        float k = (now() - t0) / dur; if (k > 1) k = 1; float a = a0 + (90 - a0) * k * k * k * k;
        C(tfm(sub), "set_localEulerAngles", V3{0, 0, a});
        if (alive(sector)) { float z = C<V3>(tfm(sub), "get_localEulerAngles").z; if (sweepDir == 1) C(sector, "UpdateAngle", aOld, z); else C(sector, "UpdateAngle", z, aOld); aOld = z; }
        if (k >= 1) { sub = nullptr; sector = nullptr; }
    }
};
static void (*o_beamBack)(Obj*, const Method*);
static void h_beamBack(Obj* b, const Method* m) {   // the main Valstrax laser ends: the character turns and the second laser sweeps up
    Obj* data = G<Obj*>(b, "BulletData"); std::string model_ = data ? str(G<Obj*>(data, "s_MODEL")) : "";
    if (model_ == "p_valstraxlaser_000" && !G<bool>(b, "isSubBullet")) try {
        Obj* sob = G<Obj*>(G<Obj*>(b, "refPBMShoter"), "SOB");
        for (auto& kv : g_live) if ((Obj*)kv.second->E == sob) if (auto p = dynamic_cast<CH106*>(kv.second.get())) { if (p->beamStartTurn()) p->subBeam(b); break; }
    } catch (...) { L("mhr: exception in the laser"); }
    o_beamBack(b, m);
}

// ============================================================ CH129 Shagaru Armor X
struct CH129 : Port {
    Ref frenzySkill, frenzyStatus, regular, frenzyL, frenzyR; bool frenzy = false, canFrenzyBullet = false, spFull = true; int frenzyNext = 0;
    void start() override {
        Obj* p0 = newPoint(tfm(self), "CustomShootPoint0", {0, 0.8f, 0}); Obj* kids = kidsOf(etf());
        setExtras({p0, child(kids, "R WeaponPoint", true)}); setShootTf(skill(0), 0, extra(0)); setShootTf(skill(1), 0, extra(1));
        if (Obj* t = skillTable(22570)) { frenzySkill = t; recalc(frenzySkill); std::string m = str(G<Obj*>(frenzySkill, "s_MODEL")); poolBase("VirustrapBullet", ("prefab/bullet/" + m).c_str(), m.c_str(), 3);
            Obj* ws = il2cpp_object_new(K("WeaponStatus")); invk(M(K("WeaponStatus"), ".ctor", 0), ws, "WeaponStatus"); frenzyStatus = ws;
            CH(ws, "CopyWeaponStatus", "WeaponStatus,Int32,Int32", G<Obj*>(at(G<Obj*>(E, "PlayerWeapons"), 1), "weaponStatus"), 0, 0); }
        regular = comp(child(kids, "fxduring_ShagaruX_000", false), "UnityEngine.ParticleSystem"); ps(regular, true);
        frenzyL = comp(child(kids, "fxduring_crazydragon_000_L", false), "UnityEngine.ParticleSystem"); frenzyR = comp(child(kids, "fxduring_crazydragon_000_R", false), "UnityEngine.ParticleSystem"); ps(frenzyL, false); ps(frenzyR, false);
        if (Obj* p2 = skillTable(G<int>(G<Obj*>(E, "CharacterData"), "n_PASSIVE_2"))) { int motion = G<int>(p2, "n_MOTION_DEF");
            Obj* list = G<Obj*>(G<Obj*>(E, "tRefPassiveskill"), "listUsePassiveskill"); int n = C<int>(list, "get_Count");
            for (int i = 0; i < n; i++) if (G<int>(G<Obj*>(C(list, "get_Item", i), "tSKILL_TABLE"), "n_ID") == motion) { canFrenzyBullet = true; break; } }
        for (const char* f : {"fxuse_ShagaruX_000", "fxuse_blackpoisonball_000", "fxhit_barrage_002"}) fxPreload(f, 2);
        P(E, "teleportInVoicePlayed", true);
    }
    void delegates() override { del("TeleportOutCharacterDependEvt", (void*)tr_tpOut); del("StageTeleportOutCharacterDependEvt", (void*)tr_stTpOut); del("StageTeleportInCharacterDependEvt", (void*)tr_stTpIn); }
    void logic() override {
        if (!len(skills())) return;
        if (reload(skill(0)) == 1) { if (!frenzy) { frenzy = true; ps(frenzyL, true); ps(frenzyR, true); fxAt("fxhit_barrage_002", pos(aimT()), qNormal()); skillSE("xa_ark02_lp"); } }
        else if (frenzy) { frenzy = false; ps(frenzyL, false); ps(frenzyR, false); skillSE("xa_ark02_stop"); }
        if (local() && frenzy && frame() >= frenzyNext && !G<bool>(single("StageSyncManager"), "bPauseAllPlayerInput")) {
            frenzyNext = frame() + F(2.0f); if (canFrenzyBullet && frenzySkill) pushDetail(frenzySkill, frenzyStatus, model(), 0); }
        Obj* bm = buffs(); bool full = G<int>(bm, "nMeasureNow") == G<int>(bm, "nMeasureMax");
        if (!spFull) { if (full) { spFull = true; skillSE("xa_ark01"); } } else if (!full) spFull = false;
    }
    void press(int id) override {
        if (cur() != -1 || id != 0 || !keyTrig(id)) return;
        int n = F(0.1f); turnToAim(); toSkl(id, n, n, 19); animId(65); weaponOff(0.01f); gravity(true); speed(cdir() * 2000, 15000);
        Obj* ws = skill(0); passive(0, ws, model()); skillCD(ws);
    }
    void release(int id) override {
        if (cur() != -1 || id != 1 || !keyTrig(id)) return;
        isSkillEventEnd = false; endBreakFrame = frame() + F(0.4f); shoot(1); toSkl(id, F(0.192f), F(0.833f), 49); setAnimate(71, 72, 73); weaponOff(0.01f);
        Obj* ws = skill(1); passive(1, ws, shootTf(ws)); skillCD(ws);
    }
    void check() override {
        if (mainSt() != 14 || animChanged() || cur() == -1) return; nowFrame = frame();
        switch (subSt()) {
            case 19: if (nowFrame >= endFrame) { toNext(F(0.167f), F(0.167f), 20); animId(66); dashing(false); speed(0, 0); } return;
            case 20: if (nowFrame >= endFrame) { toNext(F(0.2f), F(0.2f), 21); animId(67); } return;
            case 21: if (nowFrame >= endFrame) { toNext(F(0.167f), F(0.167f), 22); animId(68); } return;
            case 22: if (nowFrame >= endFrame) { toNext(F(1.5f), F(1.5f), 23); animId(69); pushSkl(model(), 0, reload(curSkill()), 0, false); fxAt("fxuse_ShagaruX_000", pos(aimT()), qNormal()); } return;
            case 23: if (nowFrame >= endFrame) { endBreakFrame = nowFrame + F(0.187f); toNext(F(0.267f), F(0.267f), 24); animId(70); } return;
            case 24: if (nowFrame >= endFrame) onEnd(); else if (isSkillEventEnd && nowFrame >= endBreakFrame) breakFrame(); return;
            case 49:
                if (nowFrame >= endFrame) onEnd();
                else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; shootDirByAim(); Obj* st = shootTf(skill(1)); pushSkl(st, 0, reload(curSkill()), 1, false); fxAt("fxuse_blackpoisonball_000", pos(st), dir() == 1 ? qNormal() : qReversed()); }
                else if (isSkillEventEnd && nowFrame >= endBreakFrame) breakFrame();
                return;
        }
    }
    void onEnd() {
        if (ignoresGravity()) gravity(false); isSkillEventEnd = false; skillEnd(true); setCur(-1); weaponOn();
        if (animateId() != 71) { Coll c = coll(); if (c.below || c.jsbBelow) { dashing(false); speed(0, 0); status(0, 3); } else status(7, 0); }
        else { dashing(false); if (held(2)) status(1, 1); else status(0, 6); }
    }
    void clear() override { isSkillEventEnd = false; gravity(false); skillEnd(true); setCur(-1); weaponOn(); }
    bool stun(bool) override { weaponOn(); return true; }
    bool dead() override { ps(regular, false); return true; }
    bool cont() override { after(0.6f, [this] { ps(regular, true); }); return true; }
    void tpOut() override { if (subSt() == 0) { float f = curFrame(); if (f > 1.5f && f <= 2) ps(regular, false); } }
    void stTpIn() override { ps(regular, false); after(0.6f, [this] { ps(regular, true); }); }
    void stTpOut() override { if (mainSt() != 12 || !G<bool>(G<Obj*>(E, "Animator"), "IsDefaultAnimator")) after(0.2f, [this] { ps(regular, true); }); }
};

// ============================================================ CH130 Gore iCO
struct CH130 : Port {
    Ref link1, linkPassive, shield, regular, frenzyL, frenzyR, rushTarget, rushBullet; int condition = -1; bool init = false, syncDone = false; V3 startPos{}, syncDir{}; V2 vel{};
    float rushSpd() { return dash() * 4.0f; }
    void start() override {
        Obj* p0 = newPoint(tfm(self), "CustomShootPoint0", {0, 0.8f, 0}); Obj* kids = kidsOf(etf());
        setExtras({p0, child(kids, "R WeaponPoint", true)}); setShootTf(skill(0), 0, extra(0)); setShootTf(skill(1), 0, extra(1));
        if (Obj* t = skillTable(22661)) { condition = G<int>(t, "n_CONDITION_ID"); int l = G<int>(t, "n_LINK_SKILL");
            if (l) if (Obj* lp = skillTable(l)) { linkPassive = lp; recalc(linkPassive); std::string m = str(G<Obj*>(linkPassive, "s_MODEL"));
                poolBase("ShieldBullet", ("prefab/bullet/" + m).c_str(), m.c_str(), 3, mkdel(K("CallbackDefs.Callback"), self, (void*)tr_tpIn /* reused: marks init */)); } }
        Obj* l1 = nullptr; invk(gen(M(K("CharacterControlHelper"), "PreloadLinkSkl", 3), {"CollideBullet"}), cch(), "PreloadLinkSkl", (Obj*)E, 1, &l1); link1 = l1;
        regular = comp(child(kids, "fxduring_GoreICO_000", false), "UnityEngine.ParticleSystem"); ps(regular, true);
        frenzyL = comp(child(kids, "fxduring_barrage_000_L", true), "UnityEngine.ParticleSystem"); frenzyR = comp(child(kids, "fxduring_barrage_000_R", true), "UnityEngine.ParticleSystem"); ps(frenzyL, false); ps(frenzyR, false);
        for (const char* f : {"fxuse_blackbombs_000", "fxuse_GoreICO_000", "fxhit_barrage_003"}) fxPreload(f, 2);
        P(E, "teleportInVoicePlayed", true);
    }
    void tpIn() override { init = true; }   // the shield bullet pool is ready (PreloadLinkComplete)
    void delegates() override { del("TeleportOutCharacterDependEvt", (void*)tr_tpOut); del("StageTeleportOutCharacterDependEvt", (void*)tr_stTpOut); del("StageTeleportInCharacterDependEvt", (void*)tr_stTpIn); del("PlayTeleportOutEffectEvt", (void*)tr_tpOutFx); }
    void tpOutFx() override { fxAt("FX_TELEPORT_OUT", E ? aimPos() : pos(tfm(self)), QI); }
    void logic() override {
        if (!init) return;
        if (hasCond(condition)) { if (!alive(shield)) { makeShield(); ps(frenzyL, true); ps(frenzyR, true); fxAt("fxhit_barrage_003", pos(aimT()), qNormal()); skillSE("ic2_black01_lp"); } }
        else if (shield) { toPool(shield); shield = nullptr; ps(frenzyL, false); ps(frenzyR, false); skillSE("ic2_black01_stop"); }
        if (alive(rushBullet) && !local() && !hasCond(-1)) recoverRush();
    }
    void makeShield() {
        Obj* ws = skill(0); Obj* s = poolGet("ShieldBullet", str(G<Obj*>(linkPassive, "s_MODEL")).c_str()); if (!s) return; shield = s;
        int rec = G<int>(E, "nBulletRecordID"); P(E, "nBulletRecordID", rec + 1);
        CH(s, "UpdateBulletData", "SKILL_TABLE,String,Int32,Int32,Int32", (Obj*)linkPassive, G<Obj*>(E, "sPlayerName"), C<int>(E, "GetNowRecordNO"), rec, 1);
        CH(s, "SetBulletAtk", "WeaponStatus", G<Obj*>(ws, "weaponStatus"), C(buffs(), "get_sBuffStatus"), nullptr); P(s, "BulletLevel", 0);
        CH(s, "BindBuffId", "Int32,Boolean,Boolean", condition, local(), false);
        CH(s, "Active", "Transform,Quaternion,LayerMask,Boolean,IAimTarget", extra(0), QI, G<int>(E, "TargetMask"), true, nullptr);
    }
    void release(int id) override {
        if (cur() != -1) return;
        if (id == 1) { if (!keyTrig(id)) return;
            setCur(id); skillEnd(false); C(E, "PlayerStopDashing"); speed(0, 0); shoot(1); syncDone = false; weaponOff(0);
            if (local()) { Obj* tgt = G<bool>(E, "UseAutoAim") ? G<Obj*>(G<Obj*>(E, "PlayerAutoAimSystem"), "AutoAimTarget") : nullptr; V2 d;
                if (tgt) { turnToAim(); rushTarget = tgt; d = norm(xy(G<V3>(tgt, "AimPosition") - aimPos())); } else { rushTarget = nullptr; d = norm(xy(shootDir())); }
                vel = {d.x * rushSpd(), d.y * rushSpd()}; skl1Dir(vel.x); Obj* ws = skill(1); skillCD(ws); passiveT(1, G<Obj*>(ws, "BulletData"), ws, shootTf(ws)); }
            isSkillEventEnd = false; startPos = aimPos(); status(14, 49); animId(68); gravity(true);
        } else if (id == 0 && keyTrig(id)) { isSkillEventEnd = false; shoot(1); endBreakFrame = frame() + F(0.62f); toSkl(id, F(0.292f), F(0.833f), 19); setAnimate(65, 66, 67); }
    }
    void check() override {
        if (animChanged()) return; if (local()) analog(2, true);
        if (mainSt() != 14 || cur() == -1) return; nowFrame = frame(); int s = subSt();
        if (s == 19) {
            if (nowFrame >= endFrame) onEnd();
            else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; shootDirByAim(); pushSkl(shootTf(skill(0)), 1, -1, 1, true); }
            else if (isSkillEventEnd && nowFrame >= endBreakFrame && (held(3) || held(4))) endFrame = nowFrame + 1;
            return; }
        if (s == 49) {
            if (curFrame() <= 1) return; bool go = local() || syncDone; if (!local() && syncDone) syncDone = false; if (!go) return;
            Obj* ws = skill(1); pushDetail(G<Obj*>(ws, "BulletData"), G<Obj*>(ws, "weaponStatus"), aimT(), G<int>(ws, "SkillLV"), Nul<V3>(v3(vel)), mkdel(K("CallbackDefs.CallbackObj"), self, (void*)tr_hit0));
            V2 n = norm(vel); vel = {n.x * rushSpd(), n.y * rushSpd()}; skl1Dir(vel.x); status(14, 50); animId(69); gravity(true); speed((int)vel.x, (int)vel.y);
            endFrame = frame() + F(0.067f); fxOn("fxuse_GoreICO_000", model(), QI); return; }
        if (s == 50) {
            bool stop = false, hit_ = false;
            if (hasCond(-1)) stop = hit_ = true;
            else { Obj* ws = skill(1); if (dist(xy(startPos), xy(aimPos())) > G<float>(G<Obj*>(ws, "BulletData"), "f_DISTANCE") || C<int64_t>(G<Obj*>(ws, "LastUseTimer"), "GetMillisecond") > 350) { stop = true; rushTarget = nullptr; } }
            if (!stop) return;
            if (!coll().below) speed(dir() * walk(), 0); else speed(0, 0); recoverRush();
            if (hit_) { isSkillEventEnd = false; endBreakFrame = frame() + F(0.9f); toSkl(1, F(0.26f), F(1.0f), 52); setAnimate(70, 70, 72); }
            else { endBreakFrame = frame() + F(0.33f); int n = inGround() ? F(0.6f) : F(0.45f); toSkl(1, n, n, 51); animId(71); }
            return; }
        if (s == 51) { if (nowFrame >= endFrame) onEnd(); else if (isSkillEventEnd && nowFrame >= endBreakFrame) breakFrame(); return; }
        if (s == 52) {
            if (nowFrame >= endFrame) onEnd();
            else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; Obj* ws = skill(1); pushDetail(link1, G<Obj*>(ws, "weaponStatus"), model(), G<int>(ws, "SkillLV")); }
            else if (isSkillEventEnd && nowFrame >= endBreakFrame) breakFrame();
        }
    }
    void onEnd() {
        if (ignoresGravity()) gravity(false); isSkillEventEnd = false; skillEnd(true); setCur(-1); weaponOn(); recoverRush(true);
        if (animateId() != 65) { if (inGround()) { dashing(false); speed(0, 0); status(0, 3); } else status(7, 0); }
        else { dashing(false); if (held(2)) status(1, 1); else status(0, 6); }
    }
    void clear() override { recoverRush(true); isSkillEventEnd = false; gravity(false); skillEnd(true); setCur(-1); weaponOn(); }
    bool stun(bool) override { weaponOn(); return true; }
    bool dead() override { ps(regular, false); return true; }
    bool cont() override { after(0.6f, [this] { ps(regular, true); }); return true; }
    void tpOut() override { if (subSt() == 0) { float f = curFrame(); if (f > 1.5f && f <= 2) ps(regular, false); } }
    void stTpIn() override { ps(regular, false); after(0.6f, [this] { ps(regular, true); }); }
    void stTpOut() override { if (mainSt() != 12 || !G<bool>(G<Obj*>(E, "Animator"), "IsDefaultAnimator")) after(0.2f, [this] { ps(regular, true); }); }
    void skl1Dir(float x) { if (fabsf(x) > 0.05f) { int n = sgn(x); if (n != dir()) setDir(n); } }
    void hit(Obj* o, int) override {   // rush hit
        if (!local() && !hasCond(-1)) return; if (G<bool>(E, "UsingVehicle")) { recoverRush(); return; }
        if (!alive(o)) return; Obj* t = tfm(o); Obj* sop = comp(t, "StageObjParam");
        if (!alive(sop)) { Obj* pc = comp(t, "PlayerCollider"); if (alive(pc) && C<bool>(pc, "IsDmgReduceShield")) sop = C(pc, "GetDmgReduceOwner"); }
        if (!alive(sop)) return; Obj* sob = G<Obj*>(sop, "tLinkSOB"); if (!alive(sob) || !isA(sob, "EnemyControllerBase")) return;
        recoverRush(); if (local()) { CH(buffs(), "AddBuff", "Int32,Int32,Int32,Int32,Boolean,String,Int32", -1, 0, 0, 0, false, "", 0); rushTarget = sob; }
    }
    bool rush(Obj* b) override { rushBullet = b; if (G<bool>(E, "UsingVehicle")) { rushTarget = nullptr; recoverRush(true); } return true; }
    bool sync(V3 d, Obj* t) override {
        if (G<bool>(E, "UsingVehicle")) { rushTarget = nullptr; recoverRush(true); return true; }
        syncDone = true; syncDir = d; rushTarget = t; if (mainSt() == 14 && subSt() == 49) { V2 n = norm(xy(syncDir)); vel = {n.x * rushSpd(), n.y * rushSpd()}; skl1Dir(vel.x); }
        return true; }
    void recoverRush(bool clearBuff = false) {
        if (clearBuff && local() && hasCond(-1)) removeCond(-1);
        if (alive(rushBullet)) { toPool(rushBullet); P(rushBullet.o, "HitCallback", (Obj*)nullptr); } rushBullet = nullptr; }
};

template<class T> static Port* makePort() { return new T(); }
static void mhrRegister() {
    PortDef d;
    d = {}; d.id = 102; d.name = "Zinogre Iris"; d.make = makePort<CH107>; d.anims = {"ch107_skill_01_crouch", "ch107_skill_01_stand", "ch107_skill_01_jump", "ch107_skill_02_crouch", "ch107_skill_02_stand", "ch107_skill_02_jump"}; g_defs.push_back(d);
    d = {}; d.id = 72; d.name = "Hunter (bowgun)"; d.make = makePort<CH091>; d.anims = {"ch091_skill_02_step1_start", "ch091_skill_02_step1_loop", "ch091_skill_02_step1_end"};
    d.tree = {{"ch091_skill_01_up", "ch091_skill_01_mid", "ch091_skill_01_down"}, {"ch091_skill_02_step2_shot_up", "ch091_skill_02_step2_shot_mid", "ch091_skill_02_step2_shot_down"},
              {"ch091_skill_01_charging_up_start", "ch091_skill_01_charging_mid_start", "ch091_skill_01_charging_down_start"}, {"ch091_skill_01_charging_up_loop", "ch091_skill_01_charging_mid_loop", "ch091_skill_01_charging_down_loop"},
              {"ch091_skill_01_charging_up_end", "ch091_skill_01_charging_mid_end", "ch091_skill_01_charging_down_end"}}; g_defs.push_back(d);
    d = {}; d.id = 71; d.name = "Hunter (katana)"; d.make = makePort<CH092>; d.anims = {"ch092_skill_01_start", "ch092_skill_01_end", "ch092_skill_02_step1_loop", "ch092_skill_02_step1_end", "ch092_skill_02_step2_start", "ch092_skill_02_step2_end"}; g_defs.push_back(d);
    d = {}; d.id = 73; d.name = "Rathalos Armor X"; d.make = makePort<CH093>; d.anims = {"ch093_skill_01", "ch093_skill_02_step2"}; d.weaponType = 1;
    d.uSrc = {"login", "logout", "win", "buster_stand_charge_atk", "buster_crouch_charge_atk", "buster_jump_charge_atk", "buster_fall_charge_atk", "buster_wallgrab_charge_atk"};
    d.uDst = {"ch093_login", "ch093_logout", "ch093_win", "ch093_skill_02_step1_stand", "ch093_skill_02_step1_Crouch", "ch093_skill_02_step1_Jump", "ch093_skill_02_step1_Fall", "ch093_skill_02_step1_Wallgrab"}; g_defs.push_back(d);
    d = {}; d.id = 101; d.name = "Crimson Valstrax Zero"; d.make = makePort<CH106>;
    d.anims = {"ch106_skill_01_stand_start", "ch106_skill_01_stand_loop", "ch106_skill_01_stand_end", "ch106_skill_01_jump_start", "ch106_skill_01_jump_loop", "ch106_skill_01_jump_end", "ch106_skill_01_crouch_start", "ch106_skill_01_crouch_loop", "ch106_skill_01_crouch_end", "ch106_skill_02_start", "ch106_skill_02_loop", "ch106_skill_02_stand_end", "ch106_skill_02_jump_end"}; g_defs.push_back(d);
    d = {}; d.id = 126; d.name = "Shagaru Armor X"; d.make = makePort<CH129>; d.anims = {"ch129_skill_01_step1_loop", "ch129_skill_01_step2_start", "ch129_skill_01_step2_loop", "ch129_skill_01_step3_start", "ch129_skill_01_step3_loop", "ch129_skill_01_step3_end", "ch129_skill_02_crouch", "ch129_skill_02_stand", "ch129_skill_02_jump"}; g_defs.push_back(d);
    d = {}; d.id = 127; d.name = "Gore iCO"; d.make = makePort<CH130>; d.anims = {"ch130_skill_01_crouch", "ch130_skill_01_stand", "ch130_skill_01_jump", "ch130_skill_02_start", "ch130_skill_02_loop", "ch130_skill_02_end", "ch130_skill_02_end_miss", "ch130_skill_02_jump_end"}; g_defs.push_back(d);
}
static void mhrInit() {   // after portsInit: the Valstrax laser
    Klass* bk = K("BeamBullet"); const Method* m = bk ? il2cpp_class_get_method_from_name(bk, "BackToPool", 0) : nullptr;
    if (m) hook(*(void**)m, (void*)h_beamBack, (void**)&o_beamBack, "BeamBullet.BackToPool"); else L("mhr: BeamBullet.BackToPool missing");
}
