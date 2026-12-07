// Devil May Cry collab (DmcCollabRestored by DarkHunter), ported from its C# controllers.
//   CH140 (139) X Dante      CH141 (140) Zero Vergil
// Both use the shared donor (port.inc); everything here follows the PC plugin step by step.

static Obj* cmOf(Obj* kids, const char* n) { Obj* t = child(kids, n, true); return t ? comp(gobj(t), "CharacterMaterial") : nullptr; }
static void cmShow(Obj* cm, bool on, float t = -1) { if (alive(cm)) CH<int>(cm, on ? "Appear" : "Disappear", "Callback,Single", nullptr, t); }
static Obj* psOf(Obj* kids, const char* n) { Obj* t = child(kids, n, false); return t ? comp(gobj(t), "UnityEngine.ParticleSystem") : nullptr; }

// ============================================================ CH140 X Dante
struct CH140 : Port {
    static constexpr int COMBO = 1512, COND = 1513, RISE = 12000;
    bool frenzy = false, init = false, winPose = false; int teleFxFrame = -1; V3 shootD{1, 0, 0};
    Ref frenzyFx, teleFx, cmGun, cmSaber, cmSaberBack, timer;
    int S0_1 = 0, S0_2 = 0, S0_3 = 0, S0_END = 0, S0_BRK = 0, S1_TRIG = 0, S1_LOOP = 0, S1_END = 0, S1_BRK = 0, LOGOUT = 0;
    void start() override {
        S0_1 = F(0.09f); S0_2 = F(0.29f); S0_3 = F(0.49f); S0_END = F(1.0f); S0_BRK = F(0.825f); S1_TRIG = F(0.25f); S1_LOOP = F(1.75f); S1_END = F(0.667f); S1_BRK = F(0.6f); LOGOUT = F(0.73f);
        Obj* sp = newPoint(tfm(self), "CustomShootPoint0", V3{0, 0.8f, 0}); Obj* kids = kidsOf(etf());
        setExtras({sp, child(kids, "R WeaponPoint", true)}); setShootTf(skill(0), 0, extra(0)); setShootTf(skill(1), 0, extra(0));
        frenzyFx = psOf(kids, "fxduring_DMCXDevilTrigger_000_(work)"); if (frenzyFx) C(gobj(frenzyFx), "SetActive", false);
        teleFx = psOf(kids, "fxdemo_DMCX_003");
        cmSaber = cmOf(kids, "SwordMesh_m"); cmSaberBack = cmOf(kids, "BackSwordMesh_m"); cmGun = cmOf(kids, "GunMesh_L_m");
        for (const char* f : {"fxuse_DMCXStinger_000", "fxuse_DMCXOverDrive_000", "fxuse_DMCXRainStorm_000", "fxuse_DMCXRainStorm_001", "fxuse_DMCXDevilTrigger_000"}) fxPreload(f, 2);
        timer = SH("OrangeTimerManager", "GetTimer", "TimerMode", 1); init = true;
    }
    void delegates() override {
        del("SetStatusCharacterDependEvt", (void*)tr_setStatus); del("PlayTeleportOutEffectEvt", (void*)tr_tpOutFx); del("TeleportOutCharacterDependEvt", (void*)tr_tpOut);
        if (isA(E, "OrangeConsoleCharacter")) del("ChangeComboSkillEventEvt", (void*)tr_combo);
    }
    void tpOutFx() override { fxAt("FX_TELEPORT_OUT", E ? aimPos() : pos(tfm(self)), QI); }
    void logic() override { if (!init || !len(skills())) return; if (reload(skill(0)) == 2) { if (!frenzy) frenzyOn(true); } else if (frenzy) frenzyOn(false); }
    void frenzyOn(bool on) {
        frenzy = on; if (frenzyFx) { C(gobj(frenzyFx), "SetActive", on); ps(frenzyFx, on); }
        if (on) fxAt("fxuse_DMCXDevilTrigger_000", pos(model()), qNormal()); skillSE(on ? "xc_majin01" : "xc_majin02");
    }
    bool stinger() { return !hasCond(COMBO); }
    int idx0() { return hasCond(COND) ? 2 : 1; }
    void press(int id) override {
        if (cur() != -1) return;
        if (id == 1 && keyTrig(id)) {
            isSkillEventEnd = false; endBreakFrame = frame() + S1_BRK; toSkl(1, S1_TRIG, S1_LOOP, 49); animId(70); weaponOff(0.01f); gun(true); gravity(true); speed(0, RISE);
            Obj* ws = skill(1); passive(1, ws, shootTf(ws)); skillCD(ws); fxAt("fxuse_DMCXRainStorm_000", pos(model()), qNormal()); voice("v_xc_skill02"); skillSE("xc_rain01");
        } else if (id == 0 && stinger() && keyTrig(id)) {
            saber(true); skillEventFrame = frame() + G<int>(cch(), "NOVASTRIKE_PREPARE_FRAME"); C(cch(), "NOVASTRIKE_Prepare", (Obj*)E, 0); voice("v_xc_skill01"); skillSE("xc_stinger01");
        }
    }
    void release(int id) override {
        if (cur() != -1 || id != 0 || stinger() || !keyTrig(id)) return;
        isSkillEventEnd = false; endBreakFrame = frame() + S0_BRK; shoot(1); toSkl(0, S0_1, S0_1, 19); setAnimate(68, 68, 69); weaponOff(0.01f); saber(true);
        Obj* ws = skill(0); passive(0, ws, shootTf(ws)); skillCD(ws); comboRemove(tid(fastBullet(ws, 1)));
        fxAt("fxuse_DMCXOverDrive_000", pos(model()), qNormal()); voice("v_xc_skill01"); skillSE("xc_stinger04");
    }
    void check() override {
        if (animChanged() || mainSt() != 14 || cur() == -1) return;
        nowFrame = frame(); int s = subSt(); Obj* ws0 = skill(0);
        if (s == 3) { if (C<bool>(cch(), "NOVASTRIKE_Loop", (Obj*)E, (Obj*)timer, 0)) saber(false); return; }
        if (s == 2) { if (cur() != 0) setCur(0);
            if (nowFrame >= skillEventFrame) { C(cch(), "NOVASTRIKE_Prepare_To_Loop", (Obj*)E, (Obj*)timer, 0, true, false); skillSE("xc_stinger02");
                CH(E, "PlaySE", "String,String,Single,Boolean,Boolean", G<Obj*>(E, "SkillSEID"), "xc_stinger03", 0.07f, false, true); }
            return; }
        if (s < 19) return;
        switch (s) {
            case 19: if (nowFrame >= endFrame) { shootDirByAim(); pushSkl(shootTf(ws0), 0, idx0(), 1, false); shootD = shootDir(); int n = S0_2 - S0_1; toNext(n, n, 20); } return;
            case 20: if (nowFrame >= endFrame) { shootDirByAim(); pushSklDir(shootTf(ws0), shootD, 0, idx0(), 0, false); shootD = shootDir(); isSkillEventEnd = false; toNext(S0_3 - S0_2, S0_END - S0_2, 21); } return;
            case 21:
                if (nowFrame >= endFrame) onEnd();
                else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; shootDirByAim(); pushSklDir(shootTf(ws0), shootD, 0, idx0(), 0, false); shootD = shootDir(); }
                else if (isSkillEventEnd && nowFrame >= endBreakFrame) breakFrame();
                return;
            case 49:
                if (nowFrame >= endFrame) { animId(72); toNext(S1_END, S1_END, 50); }
                else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; pushSkl(shootTf(skill(1)), 0, reload(curSkill()), 0, false); animId(71); dashing(false); speed(0, 0);
                    fxAt("fxuse_DMCXRainStorm_001", pos(model()), qNormal()); skillSE("xc_rain02"); }
                return;
            case 50: if (nowFrame >= endFrame) onEnd(); else if (isSkillEventEnd && nowFrame >= endBreakFrame) breakFrame(); return;
        }
    }
    void setStatus(int m, int s) override {
        if (m != 12) { if (m == 14 && s == 3) fxOn("fxuse_DMCXStinger_000", model(), QI); return; }
        if (subSt() == 1) winPose = true; else teleFxFrame = frame() + LOGOUT;
    }
    void tpOut() override { if (winPose && subSt() == 0 && frame() == teleFxFrame && teleFx) ps(teleFx, true); }
    void onEnd() {
        if (ignoresGravity()) gravity(false); isSkillEventEnd = false; skillEnd(true); setCur(-1); weaponOn(); saber(false); gun(false);
        if (inGround()) { dashing(false); speed(0, 0); status(0, 3); } else status(7, 0);
    }
    void saber(bool on, bool back = true) { if (!alive(cmSaber)) return; cmShow(cmSaber, on); if (back) cmShow(cmSaberBack, !on, 0.01f); }
    void gun(bool on) { if (!alive(cmGun)) return; if (on) CH(cmGun, "UpdateTex", "Int32", cdir() == 1 ? 0 : 1); cmShow(cmGun, on); }
    void clear() override { isSkillEventEnd = false; gravity(false); skillEnd(true); setCur(-1); saber(false); gun(false); weaponOn(); if (G<bool>(bc(), "IsActivate")) toPool(bc()); }
    bool stun(bool) override { saber(false); gun(false); weaponOn(); return true; }
    bool dead() override { gun(false); saber(false, false); return true; }
    void combo(Obj* a) override {
        if (len(a) != 2 || !isA(E, "OrangeConsoleCharacter")) return;
        bool flag = unboxInt(at(a, 0)) != 0, st = stinger();
        if (st) CH(E, "ForceChangeSkillIcon", "Int32,Sprite", 1, G<Obj*>(skill(0), "Icon"));   // Icon is a Sprite
        if (!flag) { if (st) { analog(1, false); C(E, "ClearVirtualButtonStick", 1); } else analog(1, true); }
    }
};

// ============================================================ CH141 Zero Vergil
struct CH141 : Port {
    bool frenzy = false, init = false, winPose = false, tele = false, ground = true, hasTarget = false; V3 target{};
    int seFrame = 0, fxFrame = 0, winFxFrame = -1, logoutFxFrame = -1;
    Ref frenzyFx, teleFx, saberFx, cmSaber, cmSide, link0, link1;
    int S0_TRIG = 0, S0_END = 0, S0_BRK = 0, S1_START = 0, S1_LOOP = 0, S1_END = 0, S1_SE = 0, S1_FX = 0, S1_BRK = 0, WIN = 0, LOGOUT = 0;
    void start() override {
        S0_TRIG = F(0.369f); S0_END = F(1.0f); S0_BRK = F(0.5f); S1_START = F(0.167f); S1_LOOP = F(0.417f); S1_END = F(2.0f); S1_SE = F(1.18f); S1_FX = F(1.4f); S1_BRK = F(1.6f); WIN = F(0.3f); LOGOUT = F(0.46f);
        Obj* sp = newPoint(tfm(self), "CustomShootPoint0", V3{0, 0.8f, 0}); Obj* kids = kidsOf(etf());
        setExtras({sp}); setShootTf(skill(0), 0, extra(0)); setShootTf(skill(1), 0, extra(0));
        frenzyFx = psOf(kids, "fxduring_DMCZDevilTrigger_000_(work)"); if (frenzyFx) C(gobj(frenzyFx), "SetActive", false);
        teleFx = psOf(kids, "fxdemo_DMCZ_003_(work)"); saberFx = psOf(kids, "fxdemo_DMCZ_004_(work)");
        cmSaber = cmOf(kids, "Hand_KatanaBladeMesh_A_m"); cmSide = cmOf(kids, "Waist_KatanaHandleMesh_m");
        Obj* l0 = nullptr; invk(gen(M(K("CharacterControlHelper"), "PreloadLinkSkl", 3), {"BulletBase"}), cch(), "PreloadLinkSkl", (Obj*)E, 1, &l0); link0 = l0;
        if (l0) if (int c = G<int>(l0, "n_COMBO_SKILL")) if (Obj* t = skillTable(c)) { link1 = t; recalc(link1); }
        for (const char* f : {"fxuse_DMCZHell_000", "fxuse_DMCZJudgmentCutEnd_000", "fxuse_DMCZJudgmentCutEnd_001", "fxuse_DMCZDevilTrigger_000"}) fxPreload(f, 2);
        init = true;
    }
    void delegates() override {
        del("SetStatusCharacterDependEvt", (void*)tr_setStatus); del("PlayTeleportOutEffectEvt", (void*)tr_tpOutFx); del("TeleportOutCharacterDependEvt", (void*)tr_tpOut);
        del("AnimationEndCharacterDependEvt", (void*)tr_animEnd); del("StageTeleportInCharacterDependEvt", (void*)tr_stTpIn); del("StageTeleportOutCharacterDependEvt", (void*)tr_stTpOut);
    }
    void tpOutFx() override { fxAt("FX_TELEPORT_OUT", E ? aimPos() : pos(tfm(self)), QI); }
    void stTpIn() override { cmShow(cmSide, true); }
    void stTpOut() override { cmShow(cmSide, false); }
    void logic() override { if (!init || !len(skills())) return; if (reload(skill(0)) == 1) { if (!frenzy) frenzyOn(true); } else if (frenzy) frenzyOn(false); }
    void frenzyOn(bool on) {
        frenzy = on; if (frenzyFx) { C(gobj(frenzyFx), "SetActive", on); ps(frenzyFx, on); }
        if (on) fxAt("fxuse_DMCZDevilTrigger_000", pos(model()), qNormal()); skillSE(on ? "zc_majin01" : "zc_majin02");
    }
    void press(int id) override {
        if (cur() != -1) return;
        if (id == 1 && keyTrig(id)) {
            weaponOff(0.01f); Obj* ws = skill(1); skillCD(ws); passive(1, ws, shootTf(ws)); toSkl(1, S1_START, S1_START, 49); use1(); setAnimate(68, 68, 71);
        } else if (id == 0 && keyTrig(id)) {
            isSkillEventEnd = false; endBreakFrame = frame() + S0_BRK; shoot(0); toSkl(0, S0_TRIG, S0_END, 19); setAnimate(65, 66, 67); weaponOff(0.01f);
            Obj* ws = skill(0); skillCD(ws); passive(0, ws, shootTf(ws)); fxAt("fxuse_DMCZHell_000", pos(model()), qNormal()); voice("v_zc_skill01"); skillSE("zc_earth01");
        }
    }
    void use1() {   // where Judgment Cut End lands: the locked-on target, or the skill's distance ahead (offline: no PvP teleport)
        Obj* ws = skill(1); Obj* sys = G<Obj*>(E, "PlayerAutoAimSystem"); Obj* tgt = sys ? G<Obj*>(sys, "AutoAimTarget") : nullptr; if (!alive(tgt)) tgt = nullptr;
        hasTarget = false; tele = false; ground = inGround(); float dist = G<float>(G<Obj*>(ws, "BulletData"), "f_DISTANCE"); V3 me = aimPos(), ap;
        if (!tgt) { ap = ground ? V3{me.x, pos(tfm(E)).y, me.z} : me; ap.x += (shootDir().x < 0 ? -1.0f : 1.0f) * dist; }
        else { ap = G<V3>(tgt, "AimPosition"); if (ground && fabsf(ap.y - me.y) > 0.2f) ground = false; }
        V3 d = ap - me; float l = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z); target = l <= dist || l == 0 ? ap : me + V3{d.x / l * dist, d.y / l * dist, d.z / l * dist}; hasTarget = true;   // Vector3.MoveTowards
        V3 t = target - me; float tl = sqrtf(t.x * t.x + t.y * t.y + t.z * t.z); int n = tl > 0 ? sgn(t.x / tl) : 0; if (n) setDir(n);
        fxAt("fxuse_DMCZJudgmentCutEnd_000", pos(model()), qNormal()); voice("v_zc_skill02"); skillSE("zc_jigen01");
    }
    void skill2() { isSkillEventEnd = false; endBreakFrame = frame() + S1_BRK; seFrame = frame() + S1_SE; fxFrame = frame() + S1_FX; toNext(1, S1_END, 51); }
    void check() override {
        if (animChanged() || mainSt() != 14 || cur() == -1) return;
        nowFrame = frame(); int s = subSt();
        if (s == 19) {
            if (nowFrame >= endFrame) onEnd();
            else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; pushSkl(shootTf(skill(0)), 0, reload(curSkill()), 0, false); skillSE("zc_earth02"); }
            else if (isSkillEventEnd && nowFrame >= endBreakFrame) breakFrame();
            return; }
        if (s == 50) { if (nowFrame >= endFrame) skill2(); return; }
        if (s != 51) return;
        if (nowFrame >= endFrame) { toPool(bc()); onEnd(); }
        else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; Obj* l = frenzy ? (Obj*)link1 : (Obj*)link0; if (l) pushLink(l, pos(shootTf(skill(1)))); }
        else if (isSkillEventEnd && nowFrame >= endBreakFrame) C(cch(), "CheckBreakFrame", userId(), &endBreakFrame);
        if (nowFrame == seFrame) skillSE("zc_jigen03");
        else if (nowFrame == fxFrame) { fxAt("fxuse_DMCZJudgmentCutEnd_001", pos(model()), qNormal()); if (saberFx) ps(saberFx, true); }
    }
    void pushLink(Obj* table, V3 p) { Obj* ws = curSkill(); CH(E, "PushBulletDetail", "SKILL_TABLE,WeaponStatus,Vector3,Int32", table, G<Obj*>(ws, "weaponStatus"), p, G<int>(ws, "SkillLV"), Nul<V3>(), true, Nul<int>(), nullptr, nullptr); }
    void setStatus(int m, int s) override {
        if (m == 14) {
            if (s == 50) {
                if (hasTarget && !tele) { V3 d = target - aimPos(); float k = 1000.0f / SG<float>("OrangeBattleUtility", "PPU") / SG<float>("OrangeBattleUtility", "FPS") / frameLen();   // VInt2: x1000
                    speed((int)lroundf(d.x * k), (int)lroundf(d.y * k)); animId(ground ? 69 : 72); }
                endFrame = nowFrame;
            } else if (s == 51) {
                speed(0, 0); Obj* ws = skill(1); Obj* b = bc(); int rec = G<int>(E, "nBulletRecordID"); P(E, "nBulletRecordID", rec + 1);
                CH(b, "UpdateBulletData", "SKILL_TABLE,String,Int32,Int32,Int32", G<Obj*>(ws, "BulletData"), G<Obj*>(E, "sPlayerName"), C<int>(E, "GetNowRecordNO"), rec, 1);
                CH(b, "SetBulletAtk", "WeaponStatus", G<Obj*>(ws, "weaponStatus"), C(buffs(), "get_sBuffStatus"), nullptr);
                P(b, "BulletLevel", G<int>(ws, "SkillLV")); CH(b, "Active", "LayerMask", G<int>(E, "TargetMask")); CH(b, "SetDirection", "Vector3", V3{(float)dir(), 0, 0});
                animId(ground ? 70 : 73); saber(true);
            }
            return; }
        if (m != 12) return;
        int cs = subSt();
        if (cs == 1) { winPose = true; winFxFrame = frame() + WIN; saber(true); saberToSub(); }
        else if (cs <= 0) { if (winPose) logoutFxFrame = frame() + LOGOUT; saberToSub(); }
    }
    void animEnd(int m, int s) override { if (m == 14 && s == 49) { gravity(true); if (tele && !hasTarget) skill2(); else toNext(S1_LOOP, S1_LOOP, 50); } }
    void tpOut() override { int cs = subSt(); if (cs == 1) { if (frame() == winFxFrame && teleFx) ps(teleFx, true); } else if (cs <= 0 && frame() == logoutFxFrame && saberFx) ps(saberFx, true); }
    void onEnd() {
        if (ignoresGravity()) gravity(false); isSkillEventEnd = false; skillEnd(true); setCur(-1); weaponOn(); saber(false);
        if (inGround()) { dashing(false); speed(0, 0); status(0, 3); } else status(7, 0);
    }
    void saber(bool on) { cmShow(cmSaber, on); }
    void saberToSub() {
        if (!alive(cmSaber) || !alive(cmSide) || G<Obj*>(cmSaber, "GetSubCharacterMaterials")) return;
        C(cmSaber, "ChangeDissolveTime", 0.8f); C(cmSide, "ChangeDissolveTime", 0.8f);
        CH(G<Obj*>(E, "CharacterMaterials"), "SetSubCharacterMaterial", "CharacterMaterial", (Obj*)cmSaber); CH(cmSaber, "SetSubCharacterMaterial", "CharacterMaterial", (Obj*)cmSide);
    }
    void clear() override { isSkillEventEnd = false; gravity(false); skillEnd(true); setCur(-1); weaponOn(); saber(false); cmShow(cmSide, true); if (G<bool>(bc(), "IsActivate")) toPool(bc()); }
    bool stun(bool) override { saber(false); cmShow(cmSide, true); weaponOn(); return true; }
    bool dead() override { saber(false); cmShow(cmSide, false); return true; }
    bool cont() override { cmShow(cmSide, true); return true; }
};

static void dmcRegister() {
    PortDef d;
    d = {}; d.id = 139; d.name = "X Dante"; d.make = makePort<CH140>;
    d.anims = {"ch140_skill_01_phase1_start", "ch140_skill_01_phase1_loop", "ch140_skill_01_phase1_jump_end", "ch140_skill_01_phase2_stand", "ch140_skill_01_phase2_jump", "ch140_skill_02_jump_start", "ch140_skill_02_jump_loop", "ch140_skill_02_jump_end"};
    d.blend = {"ch140_skill_01_phase1_start", "ch140_skill_01_phase1_loop"}; g_defs.push_back(d);
    d = {}; d.id = 140; d.name = "Zero Vergil"; d.make = makePort<CH141>;
    d.anims = {"ch141_skill_01_crouch", "ch141_skill_01_stand", "ch141_skill_01_jump", "ch141_skill_02_stand_start", "ch141_skill_02_stand_loop", "ch141_skill_02_stand_end", "ch141_skill_02_jump_start", "ch141_skill_02_jump_loop", "ch141_skill_02_jump_end"};
    g_defs.push_back(d);
}
