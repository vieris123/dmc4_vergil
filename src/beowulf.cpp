// beowulf.cpp: Beowulf's moves (V5.3; SE uPlayerVergil::moveAtckBeowulf*, the brief in Vibed/Vergil/v5_weapons.md "V5.3"):
// the combo (Left Straight 32 -> Right Body 33 -> Whirlwind 37 / Hyakuretsu 36 -> Straight 40), every hit chargeable;
// Kick 13 (41), Starfall (39, air), Lunar Phase (44 / DT 47 ground, 45 / DT 46 air), Rising Sun (49) -> Rising Dragon
// (50) / Divine Dragon (51) / its max (52). Skills all unlocked: the Lv2 rows win, the Lv1 ones (38, 42, 43) and the
// unreachable HighKick / HeelDrop (34 / 35, 48: no rows in SE) aren't ported.
// Ours, not SE's: the charge levels come every 15 ticks (Lv1 15, Lv2 30, max 45; the user, 2026-12-05: "charge should be
// quicker than SE, at 15 frame a pace"; SE 25 / 130 / 240), the just-release windows the 5 ticks after each level as SE's.
// Not ported: the just release's x1.5 damage and its style / DT gauge bonus (the DX9 field behind SE's
// mDamageValueCorrect isn't found yet), the gauntlets' UV glow scroll, Concentration's attack scale (V6), the DT moves'
// gauge cost (V6), the Beowulf flip jump (actions 44-46).
#include "vergil.hpp"

#include <cmath>

namespace {

constexpr float kTurn = 0.41887903f;   // setLockOnTargetAngle's 24 degrees a tick
constexpr float kLv1 = 15.0f, kLv2 = 30.0f, kMax = 45.0f, kJust = 5.0f;
constexpr int kGlowId = 12;            // the charge glow's effect id (SE setEffectConst id 12)
// the charge's sounds (style bank; SE moveAtckBeowulf* P2: LeftStraight 0x4D4290, RightBody 0x4D4B20, HyakuretsuKick
// 0x4D6370, WhirlWindKick 0x4D6BE0, MagmaDrive 0x4D7470, Straight 0x4D85E0). SE plays the one-shots at the joint's place
// (the effect's), here following that joint; the loops follow him
constexpr int kSoundChargeLv1 = 0x7A;                             // level 1 reached
constexpr int kSoundChargeLv2 = 0x7D;                             // level 2 reached, and the max
constexpr int kSoundChargeDouble = 0x9A;                          // the max, and the just release (isAtckValDouble)
constexpr int kSoundPunchLoop1 = 0x79, kSoundPunchLoop2 = 0x7C;   // the charge loop from level 1 / 2: punches
constexpr int kSoundKickLoop1 = 0x7F, kSoundKickLoop2 = 0x82;     // ... kicks (Hyakuretsu, Whirlwind)

// rows (SE atckDefTbl 0x1242AF8 rows 17-30, verbatim; weapon 0xB): attr, id, level, command kind, command, weapon,
// style, etc, as (1 ground, 2 air), cancel words. Kick 13 = style held + melee (command 81), Lunar Phase = lock-on +
// forward + melee (3), Rising Sun = lock-on + back + melee (4); the combo by the attack before (0x2X000002 = after X)
const uint32_t kRows[][14] = {
    {2, bw::kIdKick13, 7, 1, 0x51, 0xB, 0xFFFFFFFF, 0, 1, 0x03000001, 0, 0, 0, 0},
    {0, bw::kIdLunarAirDt, 3, 1, 3, 0xB, 0xFFFFFFFF, 1, 2, 1, 0, 0, 0, 0x07000005},
    {2, bw::kIdLunarDt, 7, 1, 3, 0xB, 0xFFFFFFFF, 1, 1, 0x03000001, 0, 0, 0, 0},
    {2, bw::kIdLunar, 7, 1, 3, 0xB, 0xFFFFFFFF, 0, 1, 0x03000001, 0, 0, 0, 0},
    {0, bw::kIdLunarAir, 3, 1, 3, 0xB, 0xFFFFFFFF, 0, 2, 1, 0, 0, 0, 0x07000005},
    {2, bw::kIdRisingSun, 7, 1, 4, 0xB, 0xFFFFFFFF, 0, 1, 0x03000001, 0, 0, 0, 0},
    {0, bw::kIdStraight, 2, 0, 0, 0xB, 0xFFFFFFFF, 0, 1, 1, 0x24000002, 0, 0, 0},
    {0, bw::kIdHyakuretsu, 2, 0, 0, 0xB, 0xFFFFFFFF, 0, 1, 0x01000001, 0x21000002, 0, 0, 0},
    {0, bw::kIdWhirlwind, 2, 0, 0, 0xB, 0xFFFFFFFF, 0, 1, 1, 0x21000002, 0, 0, 0},
    {0, bw::kIdRightBody, 2, 0, 0, 0xB, 0xFFFFFFFF, 0, 1, 1, 0x20000002, 0, 0, 0},
    {0, bw::kIdLeftStraight, 3, 0, 0, 0xB, 0xFFFFFFFF, 0, 1, 1, 0x01000005, 0, 0, 0x07000005},
    {0, bw::kIdStarfall, 3, 0, 0, 0xB, 0xFFFFFFFF, 0, 2, 1, 0, 0, 0, 0x07000005},
};

// ---- shared ----
bool melee_held(void* pl) { return (at<uint32_t>(pl, pf::kBtnOn) & 1) != 0; }
bool no_change_pending(void* pl) { return at<int32_t>(pl, 0x1DC0) == at<int32_t>(pl, 0x1DB4); }
bool landed(void* pl) { return at<float>(pl, pf::kVelY) <= 0.0f && api->players->is_land(pl); }
void play(void* pl, int motion, uint32_t attr, float interp, float start = 0.0f, float speed = 1.0f) {
    api->players->set_motion(pl, motion, attr, interp, start, speed);
}
void footwork(void* pl) { api->players->set_action_footwork(pl, 5.0f, 1); }
// SE setNearEmAngl(0): face the nearest enemy (here: the lock-on / soft target)
void face_target(void* pl) {
    float yaw;
    if (lockon_yaw(pl, &yaw)) face(pl, yaw);
}
// SE setBasicLandAction written inline: the ground snap, the motion (interp 3, attribute 4), the lock-on turn, the gate;
// a new move drops the last release's just bonus (SE: setActionUpperBdy zeroes mBWSaveTimer)
void land_start(void* pl, int motion) {
    if (VergilFields* f = fields_of(pl)) f->bw_just = 0;
    snap(pl);
    play(pl, motion, 4, 3.0f);
    clear_speed(pl);
    open_cancels(pl);
    se_turn(pl, kTurn);
}

// ---- the charge (SE P2 of every chargeable move; uPlayerVergil::checkGmEnd 0x4E5A30, isAtckValDouble 0x4E53B0) ----
struct Charge {
    int loop;            // the charge loop
    int rel[4];          // the release motion by level 0 / 1 / 2 / max
    float start[4];      // ... and its first frame
    int joint, max_joint;
    int glow[3];         // the const glow at the start / Lv1 / Lv2 (list 0x39)
    bool kicks;          // its charge loops are the kick ones (SE: HyakuretsuKick / WhirlWindKick)
    bool loops_past_release;   // the loops play on through the release (Straight: SE stops them when the dash ends)
};

int first_loop(const Charge& charge) { return charge.kicks ? kSoundKickLoop1 : kSoundPunchLoop1; }
int second_loop(const Charge& charge) { return charge.kicks ? kSoundKickLoop2 : kSoundPunchLoop2; }
void stop_charge_loops(void* pl, const Charge& charge) {
    stop_loop_sound(pl, kBankStyle, first_loop(charge));
    stop_loop_sound(pl, kBankStyle, second_loop(charge));
}

void charge_begin(void* pl, VergilFields* f, const Charge& c) {
    play(pl, c.loop, 4, 5.0f);
    f->bw_timer = 0.0f;
    f->bw_level = 0;
    f->bw_just = 0;
    f->bw_charging = 1;
    player_fx_joint(pl, c.glow[0], c.joint, kGlowId);
}

// a tick of the charge: -1 while it goes on, else the level it released at (melee let go, a weapon switch, the max)
int charge_tick(void* pl, VergilFields* f, const Charge& c) {
    f->bw_timer += delta(pl);
    const float t = f->bw_timer;
    if (f->bw_level < 1 && t >= kLv1) {
        f->bw_level = 1;
        player_fx_joint(pl, 0x24, c.joint, -1);                // ec130_10v0, the level-up flash
        player_fx_end(pl, kGlowId);
        player_fx_joint(pl, c.glow[1], c.joint, kGlowId);
        play_sound(pl, kBankStyle, kSoundChargeLv1, nullptr, c.joint);
        play_loop_sound(pl, kBankStyle, first_loop(c));
    }
    if (f->bw_level < 2 && t >= kLv2) {
        f->bw_level = 2;
        player_fx_joint(pl, 0x25, c.joint, -1);                // ec130_10v1
        player_fx_end(pl, kGlowId);
        player_fx_joint(pl, c.glow[2], c.joint, kGlowId);
        play_sound(pl, kBankStyle, kSoundChargeLv2, nullptr, c.joint);
        stop_loop_sound(pl, kBankStyle, first_loop(c));
        play_loop_sound(pl, kBankStyle, second_loop(c));
    }
    if (f->bw_level < 3 && t >= kMax) {
        f->bw_level = 3;
        player_fx_joint(pl, 0x56, c.max_joint, -1);            // ec130_10v3, the max glow
        // SE: at Concentration 2 only; the plugin's charge uses level 2's values (no Concentration), so always
        play_sound(pl, kBankStyle, kSoundChargeLv2, nullptr, c.max_joint);
        play_sound(pl, kBankStyle, kSoundChargeDouble, nullptr, c.max_joint);
    }
    if (f->bw_level < 3 && melee_held(pl) && no_change_pending(pl)) return -1;
    f->bw_charging = 0;
    player_fx_end(pl, kGlowId);
    const bool just = f->bw_level < 3 && ((t >= kLv1 && t <= kLv1 + kJust) || (t >= kLv2 && t <= kLv2 + kJust));
    if (just) {
        f->bw_just = 1;
        player_fx_joint(pl, 0x26, c.joint, -1);                // ec130_10v2, the just-release flash
        play_sound(pl, kBankStyle, kSoundChargeDouble, nullptr, c.joint);
    }
    if (!c.loops_past_release) stop_charge_loops(pl, c);
    return f->bw_level;
}

} // namespace

// SE movePlayerBefore 0x4E5C10: mpCollMgr->mDamageValueCorrect = 1.5 while the charge timer sits in a just window (the
// timer stays frozen after the release until the next action, so the whole released move, a Rising / Divine Dragon
// after a just Rising Sun too). DX9 has the field (uCollisionMgr +0x44; uDamage::calcPlEmCorrect 0x51B960 multiplies
// the hit by it). Ours: on while the release was just and a Beowulf move (32-52) plays; set back to 1.0 when it ends
void bw_damage_update(void* pl, VergilFields* f) {
    const uintptr_t mgr = at<uintptr_t>(pl, 0x1E8C);
    if (!mgr) return;
    const uint32_t atck = at<uint32_t>(pl, pf::kAtckId);
    const bool on = f->bw_just && at<int>(pl, pf::kAction) == 12 && atck >= bw::kIdLeftStraight && atck <= bw::kIdDivineMax;
    if (on == (f->bw_dmg != 0)) return;
    *reinterpret_cast<float*>(mgr + 0x44) = on ? 1.5f : 1.0f;
    f->bw_dmg = on ? 1 : 0;
    if (!on) f->bw_just = 0;
}

namespace {

// ---- the chargeable combo hits (moveAtckBeowulfLeftStraight 0x4D4290, RightBody 0x4D4B20, HyakuretsuKick 0x4D6370,
// WhirlWindKick 0x4D6BE0): the hit; melee still held at its free0 -> the charge loop; released -> the level's motion ----
struct Hit { uint32_t id; int normal; Charge c; };
const Hit kHits[] = {
    {bw::kIdLeftStraight, 0x303, {0x318, {0x303, 0x311, 0x340, 0x325}, {8, 0, 0, 0}, 12, 12, {0x29, 0x2A, 0x2B}}},
    {bw::kIdRightBody, 0x304, {0x319, {0x304, 0x312, 0x342, 0x326}, {7, 0, 0, 0}, 8, 8, {0x2C, 0x2D, 0x2E}}},
    {bw::kIdHyakuretsu, 0x307, {0x31A, {0x307, 0x34C, 0x34D, 0x329}, {31, 31, 31, 31}, 20, 12, {0x2F, 0x31, 0x32}, true}},
    {bw::kIdWhirlwind, 0x309, {0x31D, {0x309, 0x34E, 0x34F, 0x327}, {19, 19, 19, 19}, 20, 20, {0x2F, 0x31, 0x32}, true}},
};

void hit_tick(void* pl, uint32_t id) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    const Hit* h = nullptr;
    for (const Hit& k : kHits) if (k.id == id) h = &k;
    if (!h) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        land_start(pl, h->normal);
        ++phase;
        break;
    case 1:
        snap(pl);
        if (se_free(pl, f, 0x12)) {
            if (melee_held(pl) && no_change_pending(pl)) {
                charge_begin(pl, f, h->c);
                phase = 2;
            } else {
                phase = 3;
            }
        } else if (motion_end(pl)) {
            footwork(pl);
            return;
        }
        break;
    case 2: {
        snap(pl);
        const int lv = charge_tick(pl, f, h->c);
        if (lv < 0) break;
        play(pl, h->c.rel[lv], 4, 3.0f, h->c.start[lv]);
        face_target(pl);
        phase = 3;
        break;
    }
    case 3:
        snap(pl);
        if (motion_end(pl)) {
            footwork(pl);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

// ---- Straight (40, moveAtckBeowulfStraight 0x4D85E0): the wind-up, always into the charge loop at its free0, a dash of
// 450 cm in 4 ticks (or until a hit), then the punch for the level. SE's release motion 788 (block 20) is empty in its
// LMT: the release goes straight to the dash ----
const Charge kStraight = {0x317, {0x316, 0x313, 0x344, 0x328}, {0, 0, 0, 0}, 8, 8, {0x2C, 0x2D, 0x2E}, false, true};
constexpr float kStraightSpeed = 450.0f / 4.0f, kStraightTicks = 4.0f;   // RST_kyori / RST_Time

void straight_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        land_start(pl, 0x310);
        ++phase;
        break;
    case 1:
        snap(pl);
        if (se_free(pl, f, 0x12) || motion_end(pl)) {
            charge_begin(pl, f, kStraight);
            phase = 2;
        }
        break;
    case 2: {
        snap(pl);
        const int lv = charge_tick(pl, f, kStraight);
        if (lv < 0) break;
        face_target(pl);
        play(pl, 0x315, 4, 3.0f);
        at<float>(pl, pf::kMoveVel) = kStraightSpeed;
        at<float>(pl, pf::kMoveAcc) = 0.0f;
        f->timer0 = kStraightTicks;
        f->bw_hit = 0;
        phase = 4;
        break;
    }
    case 4:
        snap(pl);
        api->players->move_ground(pl, at<float>(pl, pf::kRotNow));
        f->timer0 -= delta(pl);
        if (f->timer0 > 0.0f && !f->bw_hit) break;
        at<float>(pl, pf::kMoveVel) = 0.0f;
        clear_speed(pl);
        play(pl, kStraight.rel[f->bw_level], 4, 0.0f);
        stop_charge_loops(pl, kStraight);   // SE: the loops end with the dash, not at the release
        phase = 5;
        break;
    case 5:
        snap(pl);
        if (motion_end(pl)) {
            footwork(pl);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

// ---- Starfall (39, moveAtckBeowulfDescentKick 0x4D3000): hang, then at frame 20 a 45 cm-a-tick dive at 45 degrees (the
// lock-on target's angle when it's 40-65 degrees below); landing kick ----
constexpr float kStarfallSpeed = 45.0f, kStarfallAngle = 45.0f;

void starfall_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        f->bw_just = 0;
        set_jump_stat(pl, false);
        play(pl, 0x30C, 4, 3.0f);
        player_fx_reg(pl, 0x27, kGlowId);                      // ec130_13v0, the dive glow (id 12, as SE)
        f->clear_on_action = 1;
        se_turn(pl, kTurn);
        at<float>(pl, pf::kJumpAng) = at<float>(pl, pf::kRotTarget);
        clear_speed(pl);
        open_cancels(pl);
        ++phase;
        break;
    case 1: {
        at<float>(pl, pf::kVelY) = 0.0f;
        at<float>(pl, pf::kAccY) = 0.0f;
        if (frame(pl) < 20.0f) break;
        float a = kStarfallAngle;
        float t[3];
        if (api->players->lockon_target(pl, t)) {
            const float* p = &at<float>(pl, pf::kPos);
            const float h = std::sqrt((t[0] - p[0]) * (t[0] - p[0]) + (t[2] - p[2]) * (t[2] - p[2]));
            const float e = std::fabs(std::atan2(p[1] - t[1], h)) * 57.2957795f;
            if (e >= 40.0f && e <= 65.0f) a = e;
        }
        const float r = a * 0.0174532925f;
        at<float>(pl, pf::kJumpAng) = at<float>(pl, pf::kRotNow);
        at<float>(pl, pf::kMoveVel) = kStarfallSpeed * std::cos(r);
        at<float>(pl, pf::kVelY) = -kStarfallSpeed * std::sin(r);
        at<float>(pl, pf::kAccY) = 0.0f;
        phase = 2;
        break;
    }
    case 2:
        api->players->calc_speed_xz(pl, at<float>(pl, pf::kJumpAng));
        if (!landed(pl)) break;
        set_land_stat(pl, true);
        clear_speed(pl);
        at<float>(pl, pf::kMoveVel) = 0.0f;
        player_fx_kill(pl, kGlowId);                           // SE killEffectId(12) on landing
        play(pl, 0x30D, 4, 3.0f);
        player_fx_reg(pl, 0x28, -1, true);                     // ec130_13v1, by the ground's material
        phase = 3;
        break;
    case 3:
        snap(pl);
        if (motion_end(pl)) {
            footwork(pl);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

// ---- Lunar Phase on the ground (44, DT 47; moveAtckBeowulfGeturinkayku 0x4D7E30): a floating start, count + 1 rolls,
// the finish dropping at -15 after it (DT: the high finisher) ----
constexpr float kLunarRise = 0.01f, kLunarFinishG1 = 0.0f, kLunarFinishG2 = -2.25f, kLunarFall = -15.0f;

void lunar_tick(void* pl, uint32_t id) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    const bool dt = id == bw::kIdLunarDt;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    const int count = 0;   // GRKMaxRollNum_Lv1 (Lv2): one roll
    switch (phase) {
    case 0: {
        f->bw_just = 0;
        play(pl, 0x350, 4, 3.0f);
        open_cancels(pl);
        se_turn(pl, kTurn);
        clear_speed(pl);
        float t[3];
        float v = 5.0f;
        if (api->players->lockon_target(pl, t)) {
            const float* p = &at<float>(pl, pf::kPos);
            v = 0.01f * std::sqrt((t[0] - p[0]) * (t[0] - p[0]) + (t[2] - p[2]) * (t[2] - p[2]));
        }
        at<float>(pl, pf::kMoveVel) = v;
        set_jump_stat(pl, false);
        f->bw_hit = 0;
        f->bw_hitfx = 0;
        ++phase;
        break;
    }
    case 1:
    case 2:
        at<float>(pl, pf::kVelY) += kLunarRise * delta(pl);
        api->players->move_ground(pl, at<float>(pl, pf::kRotNow));
        if (!motion_end(pl)) break;
        if (phase == 1) {   // SE: RollNum isn't reset at the start (a cut-off Lunar Phase shortens the next): kept
            play(pl, 0x353, 4, 3.0f);
            if (f->bw_roll >= count) {
                phase = 2;
                at<float>(pl, pf::kMoveVel) = 1.0f;
            }
            ++f->bw_roll;
            break;
        }
        at<float>(pl, pf::kMoveVel) = 0.0f;
        at<float>(pl, pf::kAccY) = 0.0f;
        face_target(pl);
        f->bw_hit = 0;
        if (dt) {
            se_turn(pl, kTurn);
            play(pl, 0x356, 4, 3.0f);
            phase = 4;
        } else {
            play(pl, 0x354, 4, 3.0f);
            phase = 3;
        }
        break;
    case 3:
        f->bw_roll = 0;
        if (!f->bw_fall) at<float>(pl, pf::kAccY) = se_free(pl, f, 0x12) || f->bw_free ? kLunarFinishG2 : kLunarFinishG1;
        if (se_free(pl, f, 0x12)) f->bw_free = 1;
        if (f->bw_hit && !f->bw_hitfx) {
            player_fx(pl, 0x44);                               // ec130_14v6
            f->bw_hitfx = 1;
        }
        if (motion_end(pl) && !f->bw_fall) {
            at<float>(pl, pf::kAccY) = kLunarFall;
            f->bw_fall = 1;
        }
        if (landed(pl)) {
            set_land_stat(pl, true);
            if (!f->bw_hitfx) player_fx_reg(pl, 0x43, -1, true);   // ec130_14v5, by the ground's material
            play(pl, 0x35A, 4, 3.0f);
            clear_speed(pl);
            f->bw_fall = f->bw_free = 0;
            phase = 10;
        }
        break;
    case 4:   // the DT finisher: up at frame 51
        if (frame(pl) < 51.0f) break;
        f->bw_roll = 0;
        se_turn(pl, kTurn);
        set_jump_stat(pl, false);
        at<float>(pl, pf::kVelY) = 12.0f;
        at<float>(pl, pf::kAccY) = -0.21f;
        phase = 5;
        break;
    case 5:
        if (landed(pl)) {
            set_land_stat(pl, true);
            clear_speed(pl);
            play(pl, 0x308, 4, 3.0f);
            phase = 10;
        } else if (motion_end(pl)) {
            api->players->set_action_fall(pl, 8, 20.0f, 0.0f, 1000000.0f);
            return;
        }
        break;
    case 10:
        snap(pl);
        if (motion_end(pl)) {
            footwork(pl);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

// ---- Lunar Phase in the air (45, DT 46; moveAtckBeowulfGeturinkaykuAir 0x4D3BE0): hangs through count + 1 rolls (DT
// four), the finish, the air move's fall ----
void lunar_air_tick(void* pl, uint32_t id) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    const int count = id == bw::kIdLunarAirDt ? 3 : 0;   // GRKAIR_DTMaxRollNumLv1 / 0 with the skill
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        f->bw_just = 0;
        play(pl, 0x350, 4, 3.0f);
        open_cancels(pl);
        se_turn(pl, kTurn);
        clear_speed(pl);
        at<float>(pl, pf::kMoveVel) = 0.0f;
        set_jump_stat(pl, false);
        f->bw_roll = 0;
        f->bw_hit = 0;
        f->bw_hitfx = 0;
        ++phase;
        break;
    case 1:
    case 2:
        at<float>(pl, pf::kVelY) = 0.0f;
        at<float>(pl, pf::kAccY) = 0.0f;
        if (!motion_end(pl)) break;
        if (phase == 1) {
            play(pl, 0x353, 4, 3.0f);
            if (f->bw_roll >= count) phase = 2;
            ++f->bw_roll;
            break;
        }
        play(pl, 0x360, 4, 3.0f);
        face_target(pl);
        f->bw_hit = 0;
        phase = 3;
        break;
    case 3:
        if (frame(pl) >= 18.0f || se_free(pl, f, 0x12)) at<float>(pl, pf::kAccY) = -0.8f;   // GRKAIR_Gravity
        if (f->bw_hit && !f->bw_hitfx) {
            player_fx(pl, 0x44);
            f->bw_hitfx = 1;
        }
        if (motion_end(pl)) {
            api->players->set_action_fall(pl, 8, 20.0f, at<float>(pl, pf::kVelY), 1000000.0f);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

// ---- Rising Sun (49, moveAtckBeowulfMagmaDrive 0x4D7470): melee held at its free0 (frames 12-22) charges; the release
// hands off by level to Rising Dragon (50), Divine Dragon (51) or its max (52); below Lv1 the plain kick ----
const Charge kRising = {0x33A, {0x332, 0x332, 0x332, 0x332}, {23, 23, 23, 23}, 8, 8, {0x2C, 0x2D, 0x2E}};

void rising_sun_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        land_start(pl, 0x332);
        ++phase;
        break;
    case 1:
        snap(pl);
        if (se_free(pl, f, 0x12) && melee_held(pl) && no_change_pending(pl)) {
            charge_begin(pl, f, kRising);
            phase = 2;
        } else if (!melee_held(pl) && (frame(pl) >= 23.0f || se_free(pl, f, 0x13))) {
            phase = 3;
        } else if (motion_end(pl)) {
            footwork(pl);
            return;
        }
        break;
    case 2: {
        snap(pl);
        const int lv = charge_tick(pl, f, kRising);
        if (lv < 0) break;
        play(pl, 0x332, 4, 3.0f, 23.0f, lv == 3 ? 3.0f : 1.0f);
        if (lv == 0) {
            phase = 3;
            break;
        }
        const uint32_t next = lv == 3 ? bw::kIdDivineMax : lv == 2 ? bw::kIdDivine : bw::kIdRisingDragon;
        api->players->set_action_atck(pl, next);
        if (next == bw::kIdRisingDragon) rising_dragon_tick(pl, next);
        else divine_dragon_tick(pl, next);
        return;
    }
    case 3:
        snap(pl);
        if (motion_end(pl)) {
            footwork(pl);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

} // namespace

// ---- Rising Dragon (50, moveAtckBeowulfRisingDragon 0x4D3590): Rising Sun's release to frame 30, then the uppercut
// jump (vy 32, gravity -1.5) ----
void rising_dragon_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        clear_speed(pl);
        at<float>(pl, pf::kMoveVel) = 0.0f;
        ++phase;
        break;
    case 1:
        snap(pl);
        if (frame(pl) < 30.0f) break;
        play(pl, 0x33C, 4, 3.0f);
        phase = 2;
        break;
    case 2:
        snap(pl);
        if (frame(pl) < 7.0f) break;
        set_jump_stat(pl, false);
        at<float>(pl, pf::kVelY) = 32.0f;                     // RD_Speed_Y
        at<float>(pl, pf::kAccY) = -1.5f;                     // RD_Add_Y
        phase = 3;
        break;
    case 3:
        if (landed(pl)) {
            api->players->set_action_land(pl);
            return;
        }
        if (motion_end(pl)) {
            api->players->set_action_fall(pl, 8, 20.0f, at<float>(pl, pf::kVelY), 1000000.0f);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

// ---- Divine Dragon (51, max 52; moveAtckBeowulfDivineDragon 0x4D3780): a hop (vy 19.6, -1.6), the landing, the big
// jump (vy 37.7, -1.7); turns toward the target throughout ----
void divine_dragon_tick(void* pl, uint32_t id) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    const bool max = id == bw::kIdDivineMax;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        clear_speed(pl);
        at<float>(pl, pf::kMoveVel) = 0.0f;
        at<uint8_t>(pl, 0x20C8) = 1;                          // mIsFlipCancel
        f->bw_free = 0;
        ++phase;
        break;
    case 1:
        snap(pl);
        if (frame(pl) < 30.0f) break;
        play(pl, max ? 0x32A : 0x35B, 4, 3.0f);
        phase = 2;
        break;
    case 2:
        snap(pl);
        if (frame(pl) < 7.0f) break;
        se_turn(pl, kTurn);
        set_jump_stat(pl, false);
        at<float>(pl, pf::kVelY) = 19.6f;                     // SRR_Speed_Y + Air_Atck_Common_Add_Y_Spd
        at<float>(pl, pf::kAccY) = -1.6f;
        phase = 3;
        break;
    case 3:
        se_turn(pl, kTurn);
        if (landed(pl)) {
            set_land_stat(pl, true);
            clear_speed(pl);
            play(pl, max ? 0x32B : 0x35C, 4, 3.0f);
            phase = 4;
        } else if (motion_end(pl) && !f->bw_free) {
            play(pl, max ? 0x32D : 0x35E, 4, 0.0f);          // the 1-frame air pose
            f->bw_free = 1;
        }
        break;
    case 4:
        se_turn(pl, kTurn);
        snap(pl);
        if (frame(pl) < 13.0f) break;
        play(pl, max ? 0x32C : 0x35D, 4, 3.0f);
        phase = 5;
        break;
    case 5:
        snap(pl);
        if (frame(pl) < 7.0f) break;
        set_jump_stat(pl, false);
        at<float>(pl, pf::kVelY) = 37.7f;                     // SRR_Speed_Y2 + Air_Atck_Common_Add_Y_Spd
        at<float>(pl, pf::kAccY) = -1.7f;                     // SRR_Add_Y2
        phase = 6;
        break;
    case 6:
        if (landed(pl)) {
            api->players->set_action_land(pl);
            return;
        }
        if (motion_end(pl)) {
            api->players->set_action_fall(pl, 8, 20.0f, at<float>(pl, pf::kVelY), 1000000.0f);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

// ---- Kick 13 (41, moveAtckBeowulfKick13R 0x4D3430): five kicks on the spot (the animation's root motion) ----
void kick13_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        land_start(pl, 0x30E);
        at<uint8_t>(pl, 0x20C8) = 1;                          // mIsFlipCancel
        player_fx_end(pl, kGlowId);                            // a Kick 13 cancelled into another
        player_fx_reg(pl, 0x45, kGlowId, true);                // ec130_17v0, by the ground's material (ends with the move)
        ++phase;
        break;
    case 1:
        snap(pl);
        if (motion_end(pl)) {
            player_fx_end(pl, kGlowId);
            footwork(pl);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

// the rows to the front of his table: add_move_row puts each in front of the ones before, so they go in backwards and
// end up in SE's order (Kick 13 and the commands before the combo, DT before plain, Whirlwind before Left Straight); the
// ticks for every id, the hand-offs (50-52) included
void register_beowulf() {
    for (int i = (int)(sizeof kRows / sizeof kRows[0]) - 1; i >= 0; --i) api->players->add_move_row(self, character, kRows[i]);
    for (const Hit& h : kHits) api->players->add_move(self, character, h.id, &hit_tick);
    api->players->add_move(self, character, bw::kIdStraight, &straight_tick);
    api->players->add_move(self, character, bw::kIdKick13, &kick13_tick);
    api->players->add_move(self, character, bw::kIdStarfall, &starfall_tick);
    api->players->add_move(self, character, bw::kIdLunar, &lunar_tick);
    api->players->add_move(self, character, bw::kIdLunarDt, &lunar_tick);
    api->players->add_move(self, character, bw::kIdLunarAir, &lunar_air_tick);
    api->players->add_move(self, character, bw::kIdLunarAirDt, &lunar_air_tick);
    api->players->add_move(self, character, bw::kIdRisingSun, &rising_sun_tick);
    api->players->add_move(self, character, bw::kIdRisingDragon, &rising_dragon_tick);
    api->players->add_move(self, character, bw::kIdDivine, &divine_dragon_tick);
    api->players->add_move(self, character, bw::kIdDivineMax, &divine_dragon_tick);
}

// ---- the Beowulf jump (SE uPlayerVergil::checkJumpBegin 0x4EBD60 -> action 44 moveActBeowulfRollingBegin 0x4D2BA0 -> 45
// moveActBeowulfRollingB 0x4D2DD0): with Beowulf in hand (SE haveBWJump: the skill, unlocked here) a neutral / forward /
// back ground jump (DX9's action 6; the side jumps, 18, stay) is his flip jump: motion 798 neutral / 799 forward / 800
// back (0x31E-0x320), take-off at free1 with jump mode 12, held jump = mode 13 (the high one), the fall speeds in steps.
// SE's jump table (pl030_jump) equals Dante's DX9 one; modes 12 / 13 are copied here (kJumpData: minXZ, maxXZ, adjXZ,
// minY, maxY, adjY, gravity, gravityDown, control; types F, L, B, R, V). SE's action 46 (moveActBeowulfRollingW, an air
// flip) has no caller in SE and isn't ported. Not ported: the take-off dust (setLandEffect), createCmnShl000.
namespace {
struct JumpData { float minXZ, maxXZ, adjXZ, minY, maxY, adjY, gravity, gravityDown, control; };
const JumpData kBwJump[2][5] = {
    {{5.5f, 7.5f, 0.0f, 34.63f, 35.64f, 1.1f, -2.59f, -1.1f, 2.125f},
     {5.5f, 7.5f, 0.0f, 34.63f, 35.64f, 1.1f, -2.59f, -1.5f, 2.125f},
     {9.0f, 7.5f, 0.0f, 37.7f, 35.64f, 1.1f, -2.59f, -1.5f, 2.125f},
     {5.5f, 7.5f, 0.0f, 34.63f, 35.64f, 1.1f, -2.59f, -1.5f, 2.125f},
     {0.0f, 0.0f, 0.0f, 34.63f, 35.64f, 1.1f, -2.59f, -1.5f, 4.25f}},
    {{7.5f, 7.5f, 0.0f, 57.45f, 35.64f, 1.1f, -4.75f, -1.5f, 2.125f},
     {7.5f, 7.5f, 0.0f, 57.45f, 35.64f, 1.1f, -4.75f, -1.5f, 2.125f},
     {11.0f, 7.5f, 0.0f, 58.75f, 35.64f, 1.1f, -4.75f, -1.5f, 2.125f},
     {7.5f, 7.5f, 0.0f, 57.45f, 35.64f, 1.1f, -4.75f, -1.5f, 2.125f},
     {0.0f, 0.0f, 0.0f, 57.45f, 35.64f, 1.1f, -4.75f, -1.5f, 4.25f}},
};
constexpr uintptr_t kJumpType = 0x16B8, kJumpMode = 0x16BC, kPoseAng = 0x16CC, kMoveAngle = 0x1E24, kDownMaxSpd = 0x2164;
constexpr int kActBwJump = 44, kActBwJumpAir = 45;
const JumpData& bw_jump_data(void* pl) {
    const int mode = at<int>(pl, kJumpMode) == 13 ? 1 : 0;
    int type = at<int>(pl, kJumpType);
    if (type < 0 || type > 4) type = 4;
    return kBwJump[mode][type];
}
// uPlayer::setJumpRate (no dash factor: he has no dash)
void bw_set_jump_rate(void* pl) {
    const JumpData& d = bw_jump_data(pl);
    at<float>(pl, pf::kMoveVel) = d.minXZ;
    at<float>(pl, pf::kMoveAcc) = d.adjXZ;
    at<float>(pl, pf::kVelY) = d.minY;
    at<float>(pl, pf::kAccY) = d.gravity;
}
float pl_param(void* pl, int i) { return at<float*>(pl, pf2::kPlParam)[i]; }
float angle_diff(float a, float b) { return rad_clamp(a - b); }
} // namespace

// slot 150's jump check went to action 6: with Beowulf, the flip instead
void bw_jump_redirect(void* pl) {
    if (at<int>(pl, pf::kAction) != 6 || held_weapon(pl) != wp::kBeowulf) return;
    api->players->set_action(pl, kActBwJump);
}

void bw_jump_begin(void* pl) {   // action 44
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    switch (phase) {
    case 0: {
        const int type = at<int>(pl, kJumpType);
        if (type == 2) {   // JUMP_TYPE_B: 800, facing the pose's way, moving the other
            api->players->set_motion(pl, 0x320, 5, 3.0f, 0.0f, 1.0f);
            const float ang = at<float>(pl, kPoseAng);
            face(pl, ang);
            at<float>(pl, pf::kJumpAng) = rad_clamp(ang + 3.14159265f);
        } else if (type == 4) {   // V: 798
            api->players->set_motion(pl, 0x31E, 5, 3.0f, 0.0f, 1.0f);
            at<float>(pl, pf::kJumpAng) = at<float>(pl, pf::kRotTarget);
        } else {   // F / L / R: 799, turning toward the stick (a fifth of the way a tick)
            api->players->set_motion(pl, 0x31F, 5, 3.0f, 0.0f, 1.0f);
            const float to = at<float>(pl, kMoveAngle);
            rotate_request(pl, to, std::fabs(angle_diff(at<float>(pl, pf::kRotNow), to) * 0.2f));
            at<float>(pl, pf::kJumpAng) = at<float>(pl, pf::kRotTarget);
        }
        at<int>(pl, kJumpMode) = 12;
        clear_speed(pl);
        init_jump_begin(pl, 0);
        set_jump_stat(pl, false);
        ++phase;
        break;
    }
    case 1:
        if (se_free(pl, f, 0x12)) phase = 2;
        break;
    case 2:
        if (se_free(pl, f, 0x13)) {   // take-off
            bw_set_jump_rate(pl);
            api->players->set_action(pl, kActBwJumpAir);
        }
        break;
    }
    end_tick(pl, f);
}

void bw_jump_air(void* pl) {   // action 45
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    const float vy = at<float>(pl, pf::kVelY);
    if (vy <= 0.0f && api->players->is_land(pl)) {
        clear_speed(pl);
        at<float>(pl, pf::kMoveVel) = 0.0f;
        at<float>(pl, pf::kMoveAcc) = 0.0f;
        api->players->set_action_land(pl);
        end_tick(pl, f);
        return;
    }
    const bool jump_held = (at<uint32_t>(pl, pf::kBtnOn) & 4) != 0;
    switch (phase) {
    case 0:
        at<float>(pl, kDownMaxSpd) = pl_param(pl, 103);
        if (!jump_held) {
            f->timer0 = 9.0f;
        } else {   // held: the high flip
            at<int>(pl, kJumpMode) = 13;
            bw_set_jump_rate(pl);
            f->timer0 = 5.0f;
        }
        ++phase;
        break;
    case 1:
        f->timer0 -= delta(pl);
        if (f->timer0 <= 0.0f) {
            if (!jump_held) at<float>(pl, pf::kAccY) = -10.0f;   // let go early: a short hop
            phase = 2;
        }
        break;
    case 2:
        if (vy < 18.5f) {
            at<float>(pl, pf::kAccY) = bw_jump_data(pl).gravityDown;
            phase = 3;
        }
        break;
    case 3:
        if (vy <= -5.0f) {
            at<float>(pl, pf::kAccY) = pl_param(pl, 94);
            phase = 4;
        }
        break;
    case 4:
        if (se_free(pl, f, 0x14)) {   // the landing-ready loop from frame 51
            api->players->set_motion(pl, motion_word(pl), 21, 0.0f, 51.0f, 1.0f);
            phase = 5;
        }
        [[fallthrough]];
    case 5:
        at<float>(pl, pf::kMoveVel) *= 0.95f;
        break;
    }
    // uPlayer::adjustJumpSpeed(-1): the stick steers him by the jump data's control, then calcSpeedXZ along the jump
    if (at<uint8_t>(pl, pf::kStickDir)) {
        const float a = at<float>(pl, kMoveAngle), c = bw_jump_data(pl).control * delta(pl);
        at<float>(pl, pf::kPos) += std::sin(a) * c;
        at<float>(pl, pf::kPos + 8) += std::cos(a) * c;
    }
    api->players->calc_speed_xz(pl, at<float>(pl, pf::kJumpAng));
    end_tick(pl, f);
}

// ---- the gauntlets' glow (SE uPlayerVergil::BW_MaterialUVControl 0x4F80E0 / 0x4F82D0, BW_MaterialUVReset,
// BW_MaterialUVFrameControl; materials XfB_N__E_C0__m00_ / _1 / _2 / _3 = his body's materials 15 / 16 / 14 / 13, the order
// Albam's conversion keeps): SE plays each one's MRL animation (CBMaterial, 0 -> 1 over 400 frames) at speed 1; a move
// drives some (Left Straight 0; Right Body, Straight, Rising Sun 2; Hyakuretsu, Whirlwind 1: at UVspeedLv0-2 = -5 / -10
// / -20 while it charges; Starfall 3, Kick 13 and Lunar Phase 3 + 1 at 1) skipping frames 91-308 (UVCutFrame), the others
// held at frame 100; the release resets them. DX9 has no material animation: the scroll goes into the material's UV
// offset (cMaterialStandard +0xB0 / +0xB4, as uPlWpLucifer::moveUvScr 0x834B30 / uPlWpPandora's do). The MRL track is
// SE's base UV offset (cbuffer 0x6C80120A, setBaseUVOffset), keys (0, 0) -> (1, 0): U, +0xB0 (Albam-side, 2026-12-06).
// The game applies it only on materials with the record's uvscroll_enable bit (word 0 bit 30), which the conversion sets.
void bw_uv_update(void* pl, VergilFields* f) {
    constexpr int kMat[4] = {15, 16, 14, 13};
    constexpr float kRate = 1.0f / 400.0f, kCut0 = 91.0f / 400.0f, kCut1 = 308.0f / 400.0f, kHeld = 100.0f / 400.0f;
    constexpr float kLvSpeed[3] = {-5.0f, -10.0f, -20.0f};
    const bool attack = at<int>(pl, pf::kAction) == 12;
    if (!attack) f->bw_charging = 0;
    const uint32_t atck = attack ? at<uint32_t>(pl, pf::kAtckId) : 0;
    int a = -1, b = -1;
    float speed = 1.0f;
    bool driven = false;
    switch (atck) {
    case bw::kIdLeftStraight: a = 0; driven = f->bw_charging != 0; break;
    case bw::kIdRightBody: case bw::kIdStraight: case bw::kIdRisingSun: a = 2; driven = f->bw_charging != 0; break;
    case bw::kIdHyakuretsu: case bw::kIdWhirlwind: a = 1; driven = f->bw_charging != 0; break;
    case bw::kIdStarfall: a = 3; driven = true; break;
    case bw::kIdKick13: case bw::kIdLunar: case bw::kIdLunarAir: case bw::kIdLunarDt: case bw::kIdLunarAirDt:
        a = 3; b = 1; driven = true; break;
    default: break;
    }
    if (driven && f->bw_charging) speed = kLvSpeed[f->bw_level < 2 ? f->bw_level : 2];
    const float dt = delta(pl);
    for (int s = 0; s < 4; ++s) {
        float& u = f->bw_uv[s];
        if (!driven) {
            u += kRate * dt;   // SE's reset: frame 0, speed 1
        } else if (s == a || s == b) {
            u += kRate * speed * dt;
            if (u >= kCut0 && u <= kCut1) u = speed > 0.0f ? kCut1 : kCut0;   // BW_MaterialUVFrameControl
        } else {
            u = kHeld;
        }
        while (u >= 1.0f) u -= 1.0f;
        while (u < 0.0f) u += 1.0f;
    }
    const uintptr_t mats = at<uintptr_t>(pl, 0xA78);
    const uint32_t n = at<uint32_t>(pl, 0xA7C);
    if (!mats || n > 64) return;
    for (uint32_t i = 0; i < n; ++i) {
        const uintptr_t m = reinterpret_cast<uintptr_t*>(mats)[i];
        if (!m) continue;
        // by index: Pandora / Lucifer match the material's id byte (+6), which his converted body leaves 0 on every
        // material (checked in the game 2026-12-06)
        for (int s = 0; s < 4; ++s)
            if (static_cast<int>(i) == kMat[s]) *reinterpret_cast<float*>(m + 0xB0) = f->bw_uv[s];
    }
}
