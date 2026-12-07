// Street Fighter V collab (SFVCollabRestored by the RXD: Derivative Work Team), ported from its C# controllers.
//   CH098 (85) Ryu      CH099 (86) Chun-Li      CH100 (87) Akuma
// All three use the shared donor (port.inc); everything here follows the PC plugin step by step.
// Chun-Li's two plugin settings (extra Spinning Bird Kick voices, no end delay) use the plugin's defaults: both on.

static void sfvThrusters(Obj* kids) { for (const char* n : {"L_Thruster", "R_Thruster"}) if (Obj* t = child(kids, n, true)) setActive(gobj(t), false); }
struct VI3 { int x, y, z; };   // VInt3

// ============================================================ CH098 Ryu
struct CH098 : Port {
    static constexpr int COND = 1232;
    int S0_TRIG = 0, S0_END = 0, S0_BRK = 0, S1_TRIG = 0, S1_END = 0, S1_BRK = 0;
    void start() override {
        S0_TRIG = F(0.16f); S0_END = F(0.833f); S0_BRK = F(0.35f); S1_TRIG = F(0.35f); S1_END = F(0.867f); S1_BRK = F(0.38f);
        Obj* kids = kidsOf(etf());
        setClips({"bskillclip0", "bskillclip1", "bskillclip2"}, {"ch098_skill_01_stand_up", "ch098_skill_01_stand_mid", "ch098_skill_01_stand_down"});   // Hadoken, aimed up / mid / down
        Obj* p1 = newPoint(tfm(self), "CustomShootPoint1", V3{0, 0, 0}); Obj* p2 = newPoint(tfm(self), "CustomShootPoint2", V3{2, 0, 0});
        sfvThrusters(kids); setExtras({child(kids, "L WeaponPoint", true), p1, p2});
        for (const char* f : {"fxuse_charge_hadoken_000", "fxuse_hadoken_000", "fxuse_charge_hadoken_001", "fxuse_hadoken_001", "fxuse_denjin_000"}) fxPreload(f, 1);
    }
    void delegates() override { del("ChangeComboSkillEventEvt", (void*)tr_combo); }
    void press(int id) override {   // Denjin Renki
        if (cur() != -1 || id != 1 || !keyTrig(id)) return;
        voice("v_ry_skill02"); skillSE("ry_denzinrenki"); setCur(id); shoot(1); endBreakFrame = frame() + S1_BRK;
        toSkl(id, S1_TRIG, S1_END, 49); setAnimate(65, 65, 65); fxAt("fxuse_denjin_000", pos(extra(1)), qbNormal());
    }
    void release(int id) override {   // Shinku Hadoken, or Denjin Hadoken after Denjin Renki
        if (cur() != -1 || id != 0 || !keyTrig(id)) return;
        setCur(id); shoot(1); int rl = reload(curSkill()); int sub; const char* fx;
        if (rl != 1) { sub = 19; fx = "fxuse_charge_hadoken_000"; voice("v_ry_skill01_1"); skillSE("ry_shinkuhado"); }
        else { sub = 20; fx = "fxuse_charge_hadoken_001"; voice("v_ry_skill01_2"); skillSE("ry_denzinhado"); }
        endBreakFrame = frame() + S0_BRK; toSkl(id, S0_TRIG, S0_END, sub); setAnimate(127, 127, 127); fxOn(fx, model(), qNormal());
    }
    V3 gxOffset() { V3 v = CH<V3>(model(), "InverseTransformPoint", "Vector3", pos(extra(0))); return V3{(float)dir() * v.x, v.y, v.z}; }
    void resetCombo(Obj* ws) { Obj* a = G<Obj*>(ws, "ComboCheckDatas"); for (int i = 0, n = len(a); i < n; i++) comboRemove(G<int>(at(a, i), "nComboSkillID")); P(ws, "Reload_index", 0); }
    bool breakHeld() { return isSkillEventEnd && nowFrame >= endBreakFrame && (held(3) || held(4)); }
    void check() override {
        if (local() && reload(skill(0)) > 0 && !hasCond(COND)) resetCombo(skill(0));   // Denjin Renki's charge ran out
        if (mainSt() != 14 || animChanged() || cur() == -1) return;
        nowFrame = frame(); int s = subSt();
        if (s == 19 || s == 20) {
            if (nowFrame >= endFrame) { setCur(-1); onEnd(); }
            else if (!isSkillEventEnd && nowFrame >= skillEventFrame) {
                isSkillEventEnd = true; Obj* ws = curSkill(); int rl = reload(ws); setShootTf(ws, 0, extra(0));
                pushSkl(extra(0), 1, rl, 0, false); passive(0, ws, shootTf(ws), Nul<V3>(), Nul<int>(rl));
                C(extra(2), "set_localPosition", gxOffset()); CH(cch(), "Play360ShootEft", "OrangeCharacter,String,Vector3", (Obj*)E, s == 19 ? "fxuse_hadoken_000" : "fxuse_hadoken_001", pos(extra(2)));
            }
            else if (breakHeld()) endFrame = nowFrame + 1;
        } else if (s == 49) {
            if (nowFrame >= endFrame) { setCur(-1); onEnd(); }
            else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; pushSkl(extra(1), 1, reload(curSkill()), 0, true); }
            else if (breakHeld()) endFrame = nowFrame + 1;
        }
    }
    void onEnd() {
        gravity(false); isSkillEventEnd = false; skillEnd(true); setCur(-1); weaponOn();
        if (coll().below) { dashing(false); C(E, "PlayerStopDashing"); status(0, 3); } else { gravity(false); status(7, 0); }
    }
    void clear() override { weaponOn(); isSkillEventEnd = false; gravity(false); skillEnd(true); setCur(-1); }
    bool stun(bool on) override { if (on) weaponOn(); return true; }
    void combo(Obj* a) override {
        if (len(a) != 2) return; int n0 = unboxInt(at(a, 0)), n1 = unboxInt(at(a, 1)); int m = mainSt();
        if (m != 11 && m != 12 && hp() > 0 && n0 == 0 && reload(skill(0)) != n1) P(skill(0), "Reload_index", n1);
    }
};

// ============================================================ CH099 Chun-Li
struct CH099 : Port {
    Ref sp0; int offsetY = 0, sklDir = -1;
    int S0_START = 0, S0_LOOP = 0, S0_END = 0, S0_BRK = 0, S1_TRIG = 0, S1_END = 0, S1_1_TRIG = 0, S1_1_END = 0, S1_1_BRK = 0;
    void start() override {
        S0_START = F(0.167f); S0_LOOP = F(0.417f); S0_END = F(0.156f); S0_BRK = F(0.1f); S1_TRIG = F(0.08f); S1_END = F(0.43f); S1_1_TRIG = F(0.08f); S1_1_END = F(0.33f); S1_1_BRK = F(0.16f);
        sp0 = newPoint(tfm(self), "CustomShootPoint0", V3{0, 0.8f, 0}); sfvThrusters(kidsOf(etf()));
        for (const char* f : {"fxuse_spiningbirdkick_000", "fxuse_hoyokusen_001", "fxuse_hoyokusen_002"}) fxPreload(f, 1);
    }
    void delegates() override { del("CheckSkillLockDirectionEvt", (void*)tr_lockDir); }
    int logicY() { return G<VI3>(G<Obj*>(E, "Controller"), "LogicPosition").y; }
    void kick(float rate) { hspeed((int)nearbyintf((float)(walk() * sklDir) * rate)); }   // Mathf.RoundToInt
    Q4 facing() { return dir() == 1 ? qbNormal() : qbReverse(); }
    void press(int id) override {
        if (cur() != -1) return;
        if (id == 1 && keyTrig(id)) {   // Hoyokusen
            voice("v_ch_skill02"); skillSE("ch_hoyokusen"); setCur(id); turnToAim(); toSkl(id, S1_TRIG, S1_END, 49); setAnimate(71, 71, 71); kick(-0.2f);
        } else if (id == 0 && keyTrig(id)) {   // Spinning Bird Kick
            static const char* v[4] = {"v_ch_skill01", "v_ch_saber01", "v_ch_saber03", "v_ch_saber05"}; voice(v[rand() % 4]);
            skillSE("ch_spining_lg"); CH(G<Obj*>(E, "SoundSource"), "PlaySE", "String,String,Single", "SkillSE_CHUNLI", "ch_spining_stop", 0.8f);
            sklDir = cdir(); setCur(id); shoot(0); toSkl(id, S0_START, S0_START, 19); setAnimate(65, 65, 68);
            offsetY = ignoresGravity() ? -1 : logicY();
        }
    }
    bool breakHeld() { return isSkillEventEnd && nowFrame >= endBreakFrame && (held(3) || held(4)); }
    void check() override {
        if (mainSt() != 14 || animChanged() || cur() == -1) return;
        nowFrame = frame(); int s = subSt();
        switch (s) {
        case 19:
            if (nowFrame >= endFrame) {
                if (G<bool>(E, "Dashing")) C(E, "PlayerStopDashing");
                Obj* ws = curSkill(); Obj* b = bc(); int rec = G<int>(E, "nBulletRecordID"); P(E, "nBulletRecordID", rec + 1);
                CH(b, "UpdateBulletData", "SKILL_TABLE,String,Int32,Int32,Int32", G<Obj*>(ws, "BulletData"), G<Obj*>(E, "sPlayerName"), C<int>(E, "GetNowRecordNO"), rec, 1);
                CH(b, "SetBulletAtk", "WeaponStatus", G<Obj*>(ws, "weaponStatus"), C(buffs(), "get_sBuffStatus"), nullptr);
                P(b, "BulletLevel", G<int>(ws, "SkillLV")); CH(b, "Active", "LayerMask", G<int>(E, "TargetMask"));
                int c = cur(); passive(c, ws, shootTf(ws, c));
                toNext(S0_LOOP, S0_LOOP, 20); setAnimate(66, 66, 69); speed((int)((float)sklDir * ((float)dash() * 2.5f)), 0);
                skillCD(ws); fxOn("fxuse_spiningbirdkick_000", model(), QI); gravity(true);
            }
            return;
        case 20:
            if (nowFrame >= endFrame) { speed(0, 0); toPool(bc()); toNext(inGround() ? 1 : S0_END, S0_BRK, 21); setAnimate(67, 67, 70); }
            return;
        case 21:
            if (nowFrame >= endFrame) onEnd(); else if (breakHeld()) endFrame = nowFrame + 1;
            return;
        case 49:
            if (nowFrame >= endFrame) { endBreakFrame = frame() + S1_1_BRK; toSkl(0, S1_1_TRIG, S1_1_END, 50); setAnimate(72, 72, 72); kick(0.2f); isSkillEventEnd = false; }
            else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { kick(0); isSkillEventEnd = true; pushSkl(sp0, 1, -1, 0, true); fxAt("fxuse_hoyokusen_001", pos(model()), facing()); }
            return;
        case 50:
            if (nowFrame >= endFrame) onEnd();
            else if (!isSkillEventEnd && nowFrame >= skillEventFrame) { isSkillEventEnd = true; kick(0); fxOn("fxuse_hoyokusen_002", model(), facing()); }
            else if (breakHeld()) endFrame = nowFrame + 1;
            return;
        }
    }
    void onEnd() {
        if (ignoresGravity()) gravity(false);
        bool same = cur() == 0 && offsetY == logicY();   // a Spinning Bird Kick that ended at the height it started
        isSkillEventEnd = false; skillEnd(true); setCur(-1); weaponOn();
        unsigned a = (unsigned)animateId();
        if (a - 65 <= 2 || a - 71 <= 1 || same) { dashing(false); speed(0, 0); status(0, 3); } else status(7, 0);
    }
    void clear() override { weaponOn(); isSkillEventEnd = false; gravity(false); skillEnd(true); setCur(-1); toPool(bc()); }
    bool stun(bool on) override { if (on) weaponOn(); return true; }
    void lockDir() override { if ((unsigned)(subSt() - 19) <= 3) setCdir(sklDir); else setCdir(-cdir()); }
};

// ============================================================ CH100 Akuma
struct CH100 : Port {
    bool inSkill = false, inSkillFx = false, syncDone = false; V3 startPos{}, syncDir{}; V2 vel{};
    Ref link1, shBullet, shFx, shTarget, shinzin, fxSkill, timer1, syncTarget;
    void start() override {
        // InitLinkSkill: the Shungokusatsu's damage data, and a local pool of plain collide bullets under its model name (see the CollideBullet hooks below)
        int l = G<int>(G<Obj*>(skill(1), "BulletData"), "n_LINK_SKILL");
        if (l) if (Obj* t = skillTable(l)) { link1 = t; recalc(link1); std::string m = str(G<Obj*>(link1, "s_MODEL"));
            Obj* g = il2cpp_object_new(K("UnityEngine.GameObject")); invk(M(K("UnityEngine.GameObject"), ".ctor", 0), g, "GameObject");
            Obj* cb = CH(g, "AddComponent", "Type", typeOf("CollideBullet")); C(g, "set_name", m.c_str()); C(g, "set_layer", G<int>(single("OrangeLayerManager"), "BulletLayer"));
            invk(gen(M(K("PoolManager"), "CreatePoolBaseLocal", 3, ",String,Int32"), {"CollideBullet"}), single("PoolManager"), "CreatePoolBaseLocal", cb, m.c_str(), 5); }
        // InitExtraMeshData
        Obj* kids = kidsOf(etf());
        setExtras({child(kids, "L WeaponPoint", true), child(kids, "R WeaponPoint", true), child(kids, "Skill0FxPoint", true), child(kids, "Skill1Point", true), child(kids, "Skill1Point02", true)});
        if (Obj* t = child(kids, "fxuse_skill", true)) fxSkill = comp(t, "UnityEngine.ParticleSystem");
        if (Obj* t = child(kids, "p_shungokusatsu_000", true)) shBullet = comp(t, "CH100_ShungokusatsuBullet");
        if (!shBullet) L("port: Akuma's Shungokusatsu bullet missing");
        timer1 = SH("OrangeTimerManager", "GetTimer", "TimerMode", 1); sfvThrusters(kids);
        for (const char* f : {"fxuse_sekia_000", "fxuse_shungokusatsu_000", "fxuse_shungokusatsu_001", "fxuse_shungokusatsu_003", "fxuse_shungokusatsu_004"}) fxPreload(f, 3);
        fxPreload("fxhit_shungokusatsu_000", 5);
    }
    void delegates() override {
        del("AnimationEndCharacterDependEvt", (void*)tr_animEnd); del("SetStatusCharacterDependEvt", (void*)tr_setStatus);
        del("CheckSkillLockDirectionEvt", (void*)tr_lockDir); del("TeleportInExtraEffectEvt", (void*)tr_tpIn);
    }
    Q4 facing() { return dir() == 1 ? qbNormal() : qbReverse(); }
    float rushSpd() { return (float)dash() * 4.0f; }
    int64_t ms(Obj* timer) { return timer ? C<int64_t>(timer, "GetMillisecond") : 0; }
    void tpIn() override { fxAt("fxdemo_gouki_000", pos(model()) + V3{1.09f * (float)dir(), 0, 0}, facing()); }
    bool sync(V3 d, Obj* t) override { syncDone = true; syncDir = d; syncTarget = t; return true; }
    bool extraInit() override { if (psPlaying(fxSkill)) ps(fxSkill, false); return true; }
    void press(int id) override { if (cur() == -1 && id == 0 && keyTrig(id)) { voice("v_go_skill01"); skillSE("go_spining"); use0(); } }       // Gou Shoryuken
    void release(int id) override { if (cur() == -1 && id == 1 && keyTrig(id)) { voice("v_go_skill02"); skillSE("go_shungokusatsu01"); use1(); } }   // Shun Goku Satsu
    void check() override { if (animChanged()) return; if (local()) analog(2, true); update(); }
    void clear() override { int c = cur(); if (c == 0) { skillEnd(true); idle(); } else if (c == 1) cancel1(); setCur(-1); }
    bool stun(bool) override { return true; }
    void setStatus(int m, int s) override {
        if ((m != 14 || subSt() != 19) && psPlaying(fxSkill)) ps(fxSkill, false);
        if (m == 12) {
            if (s == 0) weapon(-3);
            else if (s == 1) { fxAt("fxdemo_gouki_000B", pos(model()) + V3{1.09f * (float)dir(), 0, 0}, facing()); weapon(-2); }
        } else if (m == 14) {
            switch (s) {
            case 19: animSpeed(2); animId(65); break;
            case 20: gravity(true); animSpeed(2); animId(65); break;
            case 49: animId(66); bullet(skill(1)); break;
            case 50: if (fxSkill && !psPlaying(fxSkill)) ps(fxSkill, true); animId(67); speed((int)vel.x, (int)vel.y); break;
            case 51: speed(0, 0); break;
            case 53: animId(69); break;
            }
        }
    }
    void animEnd(int m, int s) override {
        if (m == 11) { if (s == 0) weapon(0); return; }
        if (m != 14) return;
        if ((unsigned)(s - 19) <= 1 || s == 53) idle();
        else if (s == 49 && local()) status(14, 50);
    }
    bool bullet(Obj* ws) override {   // CreateSkillBullet
        fresh(); if (mainSt() != 14) return true; int s = subSt();
        if ((unsigned)(s - 19) <= 1) {
            V3 p = pos(model()) + V3{(float)dir(), 0, 0};
            CH(E, "PushBulletDetail", "SKILL_TABLE,WeaponStatus,Vector3,Int32", fastBullet(ws, 0), G<Obj*>(ws, "weaponStatus"), p, G<int>(ws, "SkillLV"), Nul<V3>(), true, Nul<int>(), nullptr, nullptr);
            passive(0, ws, shootTf(ws)); skillCD(ws);
        } else if (s == 49) {
            pushDetail(G<Obj*>(ws, "BulletData"), G<Obj*>(ws, "weaponStatus"), aimT(), G<int>(ws, "SkillLV"), Nul<V3>(v3(vel)), mkdel(K("CallbackDefs.CallbackObj"), self, (void*)tr_hit0));
            passive(1, ws, shootTf(ws)); skillCD(ws);
        }
        return true;
    }
    Obj* hitFx(V3 p) { const char* n = "fxhit_shungokusatsu_000"; return out<Obj*>(invk(gen(M(K("FxManager"), "PlayReturn", 4, "String,Vector3"), {"CH100_ShungokusatsuHitFx"}), single("FxManager"), n, n, p, QI, nullptr)); }
    bool hitPlayer() {   // a -1 buff added by a hit on another player
        Obj* l = G<Obj*>(buffs(), "listBuffs"); Obj* items = G<Obj*>(l, "_items");
        for (int i = 0, n = G<int>(l, "_size"); i < n; i++) { Obj* b = at(items, i); if (b && G<int>(b, "nBuffID") == -1 && !str(G<Obj*>(b, "sPlayerID")).empty()) return true; }
        return false; }
    void shungoku(Obj* ws) {   // CreateShungokusatsuBullet
        Obj* b = shBullet;
        if (alive(b) && link1) {
            CH(b, "SetHitTarget", "Transform", (Obj*)shTarget);
            int rec = G<int>(E, "nBulletRecordID"); P(E, "nBulletRecordID", rec + 1);
            CH(b, "UpdateBulletData", "SKILL_TABLE,String,Int32,Int32,Int32", (Obj*)link1, G<Obj*>(E, "sPlayerName"), C<int>(E, "GetNowRecordNO"), rec, dir());
            CH(b, "SetBulletAtk", "WeaponStatus", G<Obj*>(ws, "weaponStatus"), C(buffs(), "get_sBuffStatus"), nullptr); P(b, "BulletLevel", G<int>(ws, "SkillLV"));
            V3 p = alive(shTarget) ? pos(shTarget) : aimPos() + V3{(float)dir(), 0, 0};
            CH(b, "Active", "Vector3,Vector3,LayerMask", p, shootDir(), G<int>(E, "TargetMask"), (Obj*)nullptr);
        }
        shTarget = nullptr;
    }
    void update() {
        if (mainSt() != 14) return; int s = subSt(); float cf = curFrame();
        if ((unsigned)(s - 19) <= 1) {
            if (cf > 1) idle();
            else if (inSkillFx && cf > 0.08f) { inSkillFx = false; fxOn("fxuse_sekia_000", extra(2), QI); }
            else if (inSkill && cf > 0.55f) { inSkill = false; bullet(skill(0)); }
            else if (cancel(0) && cf > 0.7f) idle();
            return; }
        switch (s) {
        case 49:
            if (cf <= 1) break;
            if (local()) status(14, 50);
            else if (syncDone) {
                if (alive(syncTarget)) { P(G<Obj*>(E, "PlayerAutoAimSystem"), "AutoAimTarget", (Obj*)syncTarget); turnToAim(); V2 n = xy(norm(G<V3>(syncTarget, "AimPosition") - aimPos())); vel = {n.x * rushSpd(), n.y * rushSpd()}; skl1Dir(vel.x); }
                else { V2 n = xy(norm(syncDir)); vel = {n.x * rushSpd(), n.y * rushSpd()}; skl1Dir(vel.x); }
                syncDone = false; status(14, 50); }
            break;
        case 50:
            if (hasCond(-1)) {
                C(timer1, "TimerStart"); toPool(bc()); P(bc(), "HitCallback", (Obj*)nullptr); status(14, 51);
                shFx = hitFx(aimPos() + V3{1.5f * (float)dir(), 0, 0}); if (alive(shFx)) CH(shFx, "ActivePlayBlackBG", "Boolean", hitPlayer());
                if (psPlaying(fxSkill)) ps(fxSkill, false);
            } else { Obj* ws = skill(1);
                if (dist(xy(startPos), xy(aimPos())) > G<float>(G<Obj*>(ws, "BulletData"), "f_DISTANCE") || ms(G<Obj*>(ws, "LastUseTimer")) > 350) {
                    speed(0, 0); toPool(bc()); idle(); if (psPlaying(fxSkill)) ps(fxSkill, false); } }
            break;
        case 51:
            if (inSkill) { inSkill = false; shungoku(skill(1)); }
            else if (animateId() != 68 && ms(timer1) > 100) animId(68);
            else if (ms(timer1) > 800) {
                skillSE("go_shungokusatsu03"); shinzin = fxRetOn("fxuse_shungokusatsu_003", extra(4), QI); status(14, 52);
                fxAt("fxuse_shungokusatsu_004", pos(model()), QI); }
            break;
        case 52:
            if (ms(timer1) > 1800) status(14, 53);
            else if (cancel(1) && ms(timer1) > 1400) { if (alive(shinzin)) CH(shinzin, "StopEmittingBackToPool", "Single", 0.0f); idle(); }
            break;
        case 53:
            if (cf > 1) idle(); else if (cancel(1) && cf > 0.5f) idle();
            break;
        }
    }
    void use0() {
        inSkill = inSkillFx = true; setCur(0); skillEnd(false); C(E, "PlayerStopDashing"); speed(0, 0); shoot(1); turnToAim(); weapon(1);
        status(14, coll().below ? 19 : 20);
    }
    void use1() {
        inSkill = true; setCur(1); skillEnd(false); C(E, "PlayerStopDashing"); speed(0, 0); shoot(1); gravity(true); weapon(2);
        if (local()) {
            if (G<bool>(E, "UseAutoAim")) {
                turnToAim(); Obj* sys = G<Obj*>(E, "PlayerAutoAimSystem"); Obj* tgt = sys ? G<Obj*>(sys, "AutoAimTarget") : nullptr;
                if (alive(tgt)) { V2 n = xy(norm(G<V3>(tgt, "AimPosition") - aimPos())); vel = {n.x * rushSpd(), n.y * rushSpd()}; skl1Dir(vel.x); }
                else vel = {(float)cdir() * rushSpd(), 0};
            } else { V3 d = shootDir(); vel = {d.x * rushSpd(), d.y * rushSpd()}; skl1Dir(vel.x); }
        }
        fxAt("fxuse_shungokusatsu_000", aimPos(), QI); fxAt("fxuse_shungokusatsu_001", aimPos(), QI);
        startPos = aimPos(); C(G<Obj*>(skill(1), "LastUseTimer"), "TimerStart"); status(14, 49);
    }
    void skl1Dir(float x) { if (fabsf(x) > 0.05f) { int n = sgn(x); if (n != dir()) setDir(n); } }
    void cancel1() {
        Obj* b = bc(); if (b && !G<bool>(b, "bIsEnd")) { toPool(b); P(b, "HitCallback", (Obj*)nullptr); }
        if (alive(shBullet) && !G<bool>(shBullet.o, "bIsEnd")) { toPool(shBullet); if (alive(shFx)) toPool(shFx); shFx = nullptr; }
        skillEnd(true); idle();
    }
    void hit(Obj* o, int) override {   // Skill1MoveHitCB: the rush touched someone
        if ((!local() && !hasCond(-1)) || G<bool>(E, "UsingVehicle")) return;
        if (!alive(o)) return; Obj* t = tfm(o); Obj* sop = comp(t, "StageObjParam");
        if (!alive(sop)) { Obj* pc = comp(t, "PlayerCollider"); if (alive(pc) && C<bool>(pc, "IsDmgReduceShield")) sop = C(pc, "GetDmgReduceOwner"); }
        if (!alive(sop)) return; Obj* sob = G<Obj*>(sop, "tLinkSOB"); if (!alive(sob)) return;
        bool ch = isA(sob, "OrangeCharacter"); if (!ch && !isA(sob, "EnemyControllerBase")) return;
        C(timer1, "TimerStart"); shTarget = t; Obj* b = bc(); toPool(b); P(b, "HitCallback", (Obj*)nullptr); status(14, 51);
        if (local()) { if (ch) CH(buffs(), "AddBuff", "Int32,Int32,Int32,Int32,Boolean,String,Int32", -1, 0, 0, 0, false, G<Obj*>(sob, "sPlayerID"), 0);
                       else CH(buffs(), "AddBuff", "Int32,Int32,Int32,Int32,Boolean,String,Int32", -1, 0, 0, 0, false, "", 0); }
        skillSE("go_shungokusatsu02"); shFx = hitFx(aimPos() + V3{1.5f * (float)dir(), 0, 0});
        if (alive(shFx)) CH(shFx, "ActivePlayBlackBG", "Boolean", local() || ch);
    }
    bool cancel(int k) { return anyHeld() && !held(k == 0 ? 8 : 9); }
    void idle() {   // SkillEndChnageToIdle
        skillEnd(true); dashing(false); gravity(false); gravityMul(1.0f); animSpeed(1); inSkill = inSkillFx = false; shTarget = nullptr;
        if (local() && hasCond(-1)) removeCond(-1);
        weapon(0); status(coll().below ? 0 : 7, coll().below ? 3 : 0);
    }
    void weapon(int style) { if (!weaponIdx()) return; if (style == 0) weaponOn(); else weaponOff(0.01f); }
    void lockDir() override { if ((unsigned)(subSt() - 49) > 4) setCdir(-cdir()); }
};

// ---- the plugin's CollideBullet patch, for the pooled "p_shungokusatsu_001" dummies: they follow the transform they are
// put on, only hit while Akuma rushes, and go back to their pool when done.
static void* g_fBulletData; static void* g_fModel;
static bool shDummy(Obj* b) {
    if (!b || !g_fBulletData || !g_fModel) return false; Obj* d = nullptr; il2cpp_field_get_value(b, g_fBulletData, &d); if (!d) return false;
    Obj* s = nullptr; il2cpp_field_get_value(d, g_fModel, &s); if (!s) return false;
    static const char k[] = "p_shungokusatsu_001"; int n = il2cpp_string_length(s); if (n != (int)sizeof k - 1) return false;
    uint16_t* c = il2cpp_string_chars(s); for (int i = 0; i < n; i++) if (c[i] != (uint16_t)k[i]) return false; return true; }
static Obj* shOwner(Obj* b) { Obj* pbm = G<Obj*>(b, "refPBMShoter"); Obj* sob = pbm ? G<Obj*>(pbm, "SOB") : nullptr; return alive(sob) && isA(sob, "OrangeCharacter") ? sob : nullptr; }
static void (*o_cbTrig)(Obj*, Obj*, const Method*);
static void h_cbTrig(Obj* b, Obj* col, const Method* m) {
    if (shDummy(b)) { bool go = false; try { Obj* p = shOwner(b); go = p && G<int>(p, "CurMainStatus") == 14 && G<int>(p, "CurSubStatus") == 50; } catch (...) {} if (!go) return; }
    o_cbTrig(b, col, m); }
static void (*o_cbActT)(Obj*, Obj*, V3, int, Obj*, const Method*);
static void h_cbActT(Obj* b, Obj* t, V3 d, int mask, Obj* tgt, const Method* m) {
    o_cbActT(b, t, d, mask, tgt, m);
    if (shDummy(b)) try { Obj* tf = G<Obj*>(b, "_transform"); CH(tf, "SetParent", "Transform", t); C(tf, "set_localPosition", V3{0, 0, 0}); C(tf, "set_localRotation", QI); } catch (...) { L("sfv: exception in the dummy bullet"); } }
static void (*o_cbBack)(Obj*, const Method*);
static void h_cbBack(Obj* b, const Method* m) {
    o_cbBack(b, m);
    if (shDummy(b)) try { Obj* name = G<Obj*>(b, "itemName"); invk(gen(M(K("PoolManager"), "BackToPool", 2), {"PoolBaseObject"}), single("PoolManager"), "BackToPool", b, name); } catch (...) { L("sfv: exception in the dummy bullet"); } }

static void sfvRegister() {
    PortDef d;
    d = {}; d.id = 85; d.name = "Ryu"; d.make = makePort<CH098>; d.anims = {"ch098_skill_02_stand"}; g_defs.push_back(d);
    d = {}; d.id = 86; d.name = "Chun-Li"; d.make = makePort<CH099>;
    d.anims = {"ch099_skill_01_start", "ch099_skill_01_loop", "ch099_skill_01_end", "ch099_skill_01_start", "ch099_skill_01_loop", "ch099_skill_01_end", "ch099_skill_02_step1", "ch099_skill_02_step2"}; g_defs.push_back(d);
    d = {}; d.id = 87; d.name = "Akuma"; d.make = makePort<CH100>; d.tpInFx = "fxdemo_gouki_000";
    d.anims = {"ch100_skill_01_stand", "ch100_skill_02_step1_start", "ch100_skill_02_step1_loop", "ch100_skill_02_step2_loop", "ch100_skill_02_step2_end"}; g_defs.push_back(d);
}
static void sfvInit() {   // after portsInit
    Klass* bb = K("BulletBase"); Klass* st = K("SKILL_TABLE"); g_fBulletData = bb ? ffind(bb, "BulletData") : nullptr; g_fModel = st ? ffind(st, "<s_MODEL>k__BackingField") : nullptr;   // s_MODEL is a property
    Klass* cb = K("CollideBullet"); if (!cb || !g_fBulletData || !g_fModel) { L("sfv: CollideBullet hooks not set (class %d, data %d, model %d)", cb != nullptr, g_fBulletData != nullptr, g_fModel != nullptr); return; }
    if (const Method* m = M(cb, "OnTriggerUpdate", 1)) hook(*(void**)m, (void*)h_cbTrig, (void**)&o_cbTrig, "CollideBullet.OnTriggerUpdate");
    if (const Method* m = M(cb, "Active", 4, "Transform,Vector3")) hook(*(void**)m, (void*)h_cbActT, (void**)&o_cbActT, "CollideBullet.Active");
    if (const Method* m = il2cpp_class_get_method_from_name(cb, "BackToPool", 0)) hook(*(void**)m, (void*)h_cbBack, (void**)&o_cbBack, "CollideBullet.BackToPool");
}
