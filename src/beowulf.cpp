// beowulf.cpp: Beowulf's moves (V5.3; SE uPlayerVergil::moveAtckBeowulf*, the brief in Vibed/Vergil/v5_weapons.md "V5.3"):
// the combo (Left Straight 32 -> Right Body 33 -> Whirlwind 37 / Hyakuretsu 36 -> Straight 40), every hit chargeable;
// Kick 13 (41), Starfall (39, air), Lunar Phase (44 / DT 47 ground, 45 / DT 46 air), Rising Sun (49) -> Rising Dragon
// (50) / Divine Dragon (51) / its max (52). Skills all unlocked: the Lv2 rows win, the Lv1 ones (38, 42, 43) and the
// unreachable HighKick / HeelDrop (34 / 35, 48: no rows in SE) aren't ported.
// Ours, not SE's: the charge levels come every 15 ticks (Lv1 15, Lv2 30, max 45; the user, 2026-12-05: "charge should be
// quicker than SE, at 15 frame a pace"; SE 25 / 130 / 240), the just-release windows the 5 ticks after each level as SE's.
// Also here: the just release's x1.5 (bw_damage_update), the gauntlets' glow scroll (bw_uv_update) and the Beowulf flip
// jump (actions 44 / 45). Not ported: the just release's style / DT gauge bonus, the DT moves' gauge cost, SE's air flip
// (action 46, which nothing in SE calls); Concentration's attack scale is dropped with Concentration (level 2's values).
#include "vergil.hpp"

#include <cmath>

namespace {

constexpr float kLv1 = 15.0f, kLv2 = 30.0f, kMax = 45.0f, kJust = 5.0f;
constexpr float kFootworkInterp = 5.0f;   // a move's end into footwork: 5 frames' blend
// SE LMT event group 2's free windows (se_events.inc)
// list 0x39 effects the moves place (player_fx_joint / player_fx_reg with no id)
constexpr int kFxListLv1Flash = 0x24;     // ec130_10v0, the level-up flash
constexpr int kFxListLv2Flash = 0x25;     // ec130_10v1
constexpr int kFxListJustFlash = 0x26;    // ec130_10v2, the just-release flash
constexpr int kFxListMaxGlow = 0x56;      // ec130_10v3, the max glow
constexpr int kFxListDiveGlow = 0x27;     // ec130_13v0, Starfall's dive glow (registered under kFxBeowulfGlow, as SE)
constexpr int kFxListDiveLand = 0x28;     // ec130_13v1, Starfall's landing, by the ground's material
constexpr int kFxListLunarLand = 0x43;    // ec130_14v5, Lunar Phase's landing, by the ground's material
constexpr int kFxListLunarHit = 0x44;     // ec130_14v6, Lunar Phase's hit
constexpr int kFxListKick13 = 0x45;       // ec130_17v0, Kick 13's, by the ground's material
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
void footwork(void* player) { footwork_or_fall(player, kFootworkInterp); }
// SE setNearEmAngl(0): face the nearest enemy (here: the lock-on / soft target)
void face_target(void* player) {
    float yaw;
    if (lockon_yaw(player, &yaw)) face(player, yaw);
}
// SE setBasicLandAction written inline: the ground snap, the motion (interp 3, attribute 4), the lock-on turn, the gate;
// a new move drops the last release's just bonus (SE: setActionUpperBdy zeroes mBWSaveTimer) and a charge cut off by it
void land_start(void* player, int motion) {
    if (VergilFields* fields = fields_of(player)) {
        fields->bw_just = 0;
        fields->bw_charging = 0;
    }
    snap(player);
    play(player, motion, 4, 3.0f);
    clear_speed(player);
    open_cancels(player);
    se_turn(player);
}
// the attacks whose charge loop drives the gauntlets' glow (bw_charging)
bool is_charge_move(uint32_t id) {
    return id == bw::kIdLeftStraight || id == bw::kIdRightBody || id == bw::kIdHyakuretsu || id == bw::kIdWhirlwind ||
           id == bw::kIdStraight || id == bw::kIdRisingSun;
}

// ---- the charge (SE P2 of every chargeable move; uPlayerVergil::checkGmEnd 0x4E5A30, isAtckValDouble 0x4E53B0) ----
struct Charge {
    int loop;            // the charge loop
    int release[4];      // the release motion by level 0 / 1 / 2 / max
    float start[4];      // ... and its first frame
    int joint, max_joint;
    int glow[3];         // the const glow at the start / Lv1 / Lv2 (list 0x39)
    bool kicks;          // its charge loops are the kick ones (SE: HyakuretsuKick / WhirlWindKick)
    bool loops_past_release;   // the loops play on through the release (Straight: SE stops them when the dash ends)
};

int first_loop(const Charge& charge) { return charge.kicks ? kSoundKickLoop1 : kSoundPunchLoop1; }
int second_loop(const Charge& charge) { return charge.kicks ? kSoundKickLoop2 : kSoundPunchLoop2; }
void stop_charge_loops(void* player, const Charge& charge) {
    stop_loop_sound(player, kBankStyle, first_loop(charge));
    stop_loop_sound(player, kBankStyle, second_loop(charge));
}

void charge_begin(void* player, VergilFields* fields, const Charge& charge) {
    play(player, charge.loop, 4, 5.0f);
    fields->bw_timer = 0.0f;
    fields->bw_level = 0;
    fields->bw_just = 0;
    fields->bw_charging = 1;
    player_fx_joint(player, charge.glow[0], charge.joint, kFxBeowulfGlow);
}

// a tick of the charge: -1 while it goes on, else the level it released at (melee let go, a weapon switch, the max)
int charge_tick(void* player, VergilFields* fields, const Charge& charge) {
    fields->bw_timer += delta(player);
    const float timer = fields->bw_timer;
    if (fields->bw_level < 1 && timer >= kLv1) {
        fields->bw_level = 1;
        player_fx_joint(player, kFxListLv1Flash, charge.joint, -1);
        player_fx_end(player, kFxBeowulfGlow);
        player_fx_joint(player, charge.glow[1], charge.joint, kFxBeowulfGlow);
        play_sound(player, kBankStyle, kSoundChargeLv1, nullptr, charge.joint);
        play_loop_sound(player, kBankStyle, first_loop(charge));
    }
    if (fields->bw_level < 2 && timer >= kLv2) {
        fields->bw_level = 2;
        player_fx_joint(player, kFxListLv2Flash, charge.joint, -1);
        player_fx_end(player, kFxBeowulfGlow);
        player_fx_joint(player, charge.glow[2], charge.joint, kFxBeowulfGlow);
        play_sound(player, kBankStyle, kSoundChargeLv2, nullptr, charge.joint);
        stop_loop_sound(player, kBankStyle, first_loop(charge));
        play_loop_sound(player, kBankStyle, second_loop(charge));
    }
    if (fields->bw_level < 3 && timer >= kMax) {
        fields->bw_level = 3;
        player_fx_joint(player, kFxListMaxGlow, charge.max_joint, -1);
        // SE: at Concentration 2 only; the plugin's charge uses level 2's values (no Concentration), so always
        play_sound(player, kBankStyle, kSoundChargeLv2, nullptr, charge.max_joint);
        play_sound(player, kBankStyle, kSoundChargeDouble, nullptr, charge.max_joint);
    }
    if (fields->bw_level < 3 && melee_held(player) && no_change_pending(player)) return -1;
    fields->bw_charging = 0;
    player_fx_end(player, kFxBeowulfGlow);
    const bool just = fields->bw_level < 3 && ((timer >= kLv1 && timer <= kLv1 + kJust) || (timer >= kLv2 && timer <= kLv2 + kJust));
    if (just) {
        fields->bw_just = 1;
        player_fx_joint(player, kFxListJustFlash, charge.joint, -1);
        play_sound(player, kBankStyle, kSoundChargeDouble, nullptr, charge.joint);
    }
    if (!charge.loops_past_release) stop_charge_loops(player, charge);
    return fields->bw_level;
}

} // namespace

// SE movePlayerBefore 0x4E5C10: mpCollMgr->mDamageValueCorrect = 1.5 while the charge timer sits in a just window (the
// timer stays frozen after the release until the next action, so the whole released move, a Rising / Divine Dragon
// after a just Rising Sun too). DX9 has the field (uCollisionMgr +0x44; uDamage::calcPlEmCorrect 0x51B960 multiplies
// the hit by it). Ours: on while the release was just and a Beowulf move (32-52) plays; set back to 1.0 when it ends
constexpr float kJustDamage = 1.5f;
void bw_damage_update(void* player, VergilFields* fields) {
    const uint32_t attack = at<uint32_t>(player, pf::kAtckId);
    const bool on = fields->bw_just && in_action(player, kActAttack) && attack >= bw::kIdLeftStraight &&
                    attack <= bw::kIdDivineMax;
    if (on == (fields->bw_dmg != 0)) return;
    api->players->set_damage_scale(player, on ? kJustDamage : 1.0f);   // mDamageValueCorrect (API 24)
    fields->bw_dmg = on ? 1 : 0;
    if (!on) fields->bw_just = 0;
}

namespace {

// ---- the chargeable combo hits (moveAtckBeowulfLeftStraight 0x4D4290, RightBody 0x4D4B20, HyakuretsuKick 0x4D6370,
// WhirlWindKick 0x4D6BE0): the hit; melee still held at its free0 -> the charge loop; released -> the level's motion ----
struct Hit { uint32_t id; int normal; Charge charge; };
const Hit kHits[] = {
    {bw::kIdLeftStraight, 0x303, {0x318, {0x303, 0x311, 0x340, 0x325}, {8, 0, 0, 0}, 12, 12, {0x29, 0x2A, 0x2B}}},
    {bw::kIdRightBody, 0x304, {0x319, {0x304, 0x312, 0x342, 0x326}, {7, 0, 0, 0}, 8, 8, {0x2C, 0x2D, 0x2E}}},
    {bw::kIdHyakuretsu, 0x307, {0x31A, {0x307, 0x34C, 0x34D, 0x329}, {31, 31, 31, 31}, 20, 12, {0x2F, 0x31, 0x32}, true}},
    {bw::kIdWhirlwind, 0x309, {0x31D, {0x309, 0x34E, 0x34F, 0x327}, {19, 19, 19, 19}, 20, 20, {0x2F, 0x31, 0x32}, true}},
};

void hit_tick(void* player, uint32_t id) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    const Hit* hit = nullptr;
    for (const Hit& candidate : kHits) if (candidate.id == id) hit = &candidate;
    if (!hit) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:
        land_start(player, hit->normal);
        ++phase;
        break;
    case 1:
        snap(player);
        if (window_crossed(player, fields, kSeFree0)) {
            if (melee_held(player) && no_change_pending(player)) {
                charge_begin(player, fields, hit->charge);
                phase = 2;
            } else {
                phase = 3;
            }
        } else if (motion_end(player)) {
            footwork(player);
            return;
        }
        break;
    case 2: {
        snap(player);
        const int level = charge_tick(player, fields, hit->charge);
        if (level < 0) break;
        play(player, hit->charge.release[level], 4, 3.0f, hit->charge.start[level]);
        face_target(player);
        phase = 3;
        break;
    }
    case 3:
        snap(player);
        if (motion_end(player)) {
            footwork(player);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

// ---- Straight (40, moveAtckBeowulfStraight 0x4D85E0): the wind-up, always into the charge loop at its free0, a dash of
// 450 cm in 4 ticks (or until a hit), then the punch for the level. SE's release motion 788 (block 20) is empty in its
// LMT: the release goes straight to the dash ----
const Charge kStraight = {0x317, {0x316, 0x313, 0x344, 0x328}, {0, 0, 0, 0}, 8, 8, {0x2C, 0x2D, 0x2E}, false, true};
constexpr float kStraightSpeed = 450.0f / 4.0f, kStraightTicks = 4.0f;   // RST_kyori / RST_Time

void straight_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:
        land_start(player, 0x310);
        ++phase;
        break;
    case 1:
        snap(player);
        if (window_crossed(player, fields, kSeFree0) || motion_end(player)) {
            charge_begin(player, fields, kStraight);
            phase = 2;
        }
        break;
    case 2: {
        snap(player);
        const int level = charge_tick(player, fields, kStraight);
        if (level < 0) break;
        face_target(player);
        play(player, 0x315, 4, 3.0f);
        at<float>(player, pf::kMoveVel) = kStraightSpeed;
        at<float>(player, pf::kMoveAcc) = 0.0f;
        fields->timer0 = kStraightTicks;
        fields->bw_hit = 0;
        phase = 4;
        break;
    }
    case 4:
        snap(player);
        api->players->move_ground(player, at<float>(player, pf::kRotNow));
        fields->timer0 -= delta(player);
        if (fields->timer0 > 0.0f && !fields->bw_hit) break;
        at<float>(player, pf::kMoveVel) = 0.0f;
        clear_speed(player);
        play(player, kStraight.release[fields->bw_level], 4, 0.0f);
        stop_charge_loops(player, kStraight);   // SE: the loops end with the dash, not at the release
        phase = 5;
        break;
    case 5:
        snap(player);
        if (motion_end(player)) {
            footwork(player);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

// ---- Starfall (39, moveAtckBeowulfDescentKick 0x4D3000): hang, then at frame 20 a 45 cm-a-tick dive at 45 degrees (the
// lock-on target's angle when it's 40-65 degrees below); landing kick ----
constexpr float kStarfallSpeed = 45.0f, kStarfallAngle = 45.0f, kStarfallDiveFrame = 20.0f;
constexpr float kStarfallMinAngle = 40.0f, kStarfallMaxAngle = 65.0f;
constexpr float kRadToDeg = 57.2957795f, kDegToRad = 0.0174532925f;

void starfall_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:
        fields->bw_just = 0;
        fields->bw_charging = 0;
        set_jump_stat(player, false);
        play(player, 0x30C, 4, 3.0f);
        player_fx_reg(player, kFxListDiveGlow, kFxBeowulfGlow);
        fields->clear_on_action = 1;
        se_turn(player);
        at<float>(player, pf::kJumpAng) = at<float>(player, pf::kRotTarget);
        clear_speed(player);
        open_cancels(player);
        ++phase;
        break;
    case 1: {
        vel_y(player) = 0.0f;
        acc_y(player) = 0.0f;
        if (frame(player) < kStarfallDiveFrame) break;
        float angle = kStarfallAngle;
        float target[3];
        if (api->players->lockon_target(player, target)) {
            const float* position = unit_pos(player);
            const float below = std::fabs(std::atan2(position[1] - target[1], dist_xz(position, target))) * kRadToDeg;
            if (below >= kStarfallMinAngle && below <= kStarfallMaxAngle) angle = below;
        }
        const float radians = angle * kDegToRad;
        at<float>(player, pf::kJumpAng) = at<float>(player, pf::kRotNow);
        at<float>(player, pf::kMoveVel) = kStarfallSpeed * std::cos(radians);
        vel_y(player) = -kStarfallSpeed * std::sin(radians);
        acc_y(player) = 0.0f;
        phase = 2;
        break;
    }
    case 2:
        api->players->calc_speed_xz(player, at<float>(player, pf::kJumpAng));
        if (!landed(player)) break;
        set_land_stat(player, true);
        clear_speed(player);
        at<float>(player, pf::kMoveVel) = 0.0f;
        player_fx_kill(player, kFxBeowulfGlow);                 // SE killEffectId(12) on landing
        play(player, 0x30D, 4, 3.0f);
        player_fx_reg(player, kFxListDiveLand, -1, true);
        phase = 3;
        break;
    case 3:
        snap(player);
        if (motion_end(player)) {
            footwork(player);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

// ---- Lunar Phase on the ground (44, DT 47; moveAtckBeowulfGeturinkayku 0x4D7E30): a floating start, one roll
// (GRKMaxRollNum Lv2 = 0 more), the finish dropping at -15 after it (DT: the high finisher). SE's roll count carries
// over from a cut-off Lunar Phase, but with no extra roll here that changes nothing on the ground ----
constexpr float kLunarRise = 0.01f, kLunarFinishG1 = 0.0f, kLunarFinishG2 = -2.25f, kLunarFall = -15.0f;
constexpr float kLunarApproach = 0.01f;   // the start's move speed: this share of the target's distance (5 without one)
constexpr float kLunarDtRiseFrame = 51.0f, kLunarDtSpeedY = 12.0f, kLunarDtGravity = -0.21f;

void lunar_tick(void* player, uint32_t id) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    const bool devil = id == bw::kIdLunarDt;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0: {
        fields->bw_just = 0;
        fields->bw_charging = 0;
        play(player, 0x350, 4, 3.0f);
        open_cancels(player);
        se_turn(player);
        clear_speed(player);
        float target[3];
        float speed = 5.0f;
        if (api->players->lockon_target(player, target)) speed = kLunarApproach * dist_xz(unit_pos(player), target);
        at<float>(player, pf::kMoveVel) = speed;
        set_jump_stat(player, false);
        fields->bw_hit = 0;
        fields->bw_hitfx = 0;
        // the finish's state: only its own landing cleared these, so a Divine Dragon (its air pose) or a Lunar Phase cut
        // off between its finish and its landing left them set, and the next finish dropped at once or never landed
        fields->bw_fall = 0;
        fields->bw_free = 0;
        ++phase;
        break;
    }
    case 1:
    case 2:
        vel_y(player) += kLunarRise * delta(player);
        api->players->move_ground(player, at<float>(player, pf::kRotNow));
        if (!motion_end(player)) break;
        if (phase == 1) {   // the roll
            play(player, 0x353, 4, 3.0f);
            phase = 2;
            at<float>(player, pf::kMoveVel) = 1.0f;
            break;
        }
        at<float>(player, pf::kMoveVel) = 0.0f;
        acc_y(player) = 0.0f;
        face_target(player);
        fields->bw_hit = 0;
        if (devil) {
            se_turn(player);
            play(player, 0x356, 4, 3.0f);
            phase = 4;
        } else {
            play(player, 0x354, 4, 3.0f);
            phase = 3;
        }
        break;
    case 3: {
        const bool in_free0 = window_crossed(player, fields, kSeFree0) != nullptr;
        if (!fields->bw_fall) acc_y(player) = in_free0 || fields->bw_free ? kLunarFinishG2 : kLunarFinishG1;
        if (in_free0) fields->bw_free = 1;
        if (fields->bw_hit && !fields->bw_hitfx) {
            player_fx(player, kFxListLunarHit);
            fields->bw_hitfx = 1;
        }
        if (motion_end(player) && !fields->bw_fall) {
            acc_y(player) = kLunarFall;
            fields->bw_fall = 1;
        }
        if (landed(player)) {
            set_land_stat(player, true);
            if (!fields->bw_hitfx) player_fx_reg(player, kFxListLunarLand, -1, true);
            play(player, 0x35A, 4, 3.0f);
            clear_speed(player);
            fields->bw_fall = fields->bw_free = 0;
            phase = 10;
        }
        break;
    }
    case 4:   // the DT finisher: up at frame 51
        if (frame(player) < kLunarDtRiseFrame) break;
        se_turn(player);
        set_jump_stat(player, false);
        vel_y(player) = kLunarDtSpeedY;
        acc_y(player) = kLunarDtGravity;
        phase = 5;
        break;
    case 5:
        if (landed(player)) {
            set_land_stat(player, true);
            clear_speed(player);
            play(player, 0x308, 4, 3.0f);
            phase = 10;
        } else if (motion_end(player)) {
            fall_after_move(player, 0.0f);
            return;
        }
        break;
    case 10:
        snap(player);
        if (motion_end(player)) {
            footwork(player);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

// ---- Lunar Phase in the air (45, DT 46; moveAtckBeowulfGeturinkaykuAir 0x4D3BE0): hangs through count + 1 rolls (DT
// four), the finish, the air move's fall ----
constexpr float kLunarAirGravity = -0.8f, kLunarAirGravityFrame = 18.0f;   // GRKAIR_Gravity, from frame 18 or free0

void lunar_air_tick(void* player, uint32_t id) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    const int count = id == bw::kIdLunarAirDt ? 3 : 0;   // GRKAIR_DTMaxRollNumLv1 / 0 with the skill
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:
        fields->bw_just = 0;
        fields->bw_charging = 0;
        play(player, 0x350, 4, 3.0f);
        open_cancels(player);
        se_turn(player);
        clear_speed(player);
        at<float>(player, pf::kMoveVel) = 0.0f;
        set_jump_stat(player, false);
        fields->bw_roll = 0;
        fields->bw_hit = 0;
        fields->bw_hitfx = 0;
        ++phase;
        break;
    case 1:
    case 2:
        vel_y(player) = 0.0f;
        acc_y(player) = 0.0f;
        if (!motion_end(player)) break;
        if (phase == 1) {
            play(player, 0x353, 4, 3.0f);
            if (fields->bw_roll >= count) phase = 2;
            ++fields->bw_roll;
            break;
        }
        play(player, 0x360, 4, 3.0f);
        face_target(player);
        fields->bw_hit = 0;
        phase = 3;
        break;
    case 3:
        if (frame(player) >= kLunarAirGravityFrame || window_crossed(player, fields, kSeFree0)) acc_y(player) = kLunarAirGravity;
        if (fields->bw_hit && !fields->bw_hitfx) {
            player_fx(player, kFxListLunarHit);
            fields->bw_hitfx = 1;
        }
        if (motion_end(player)) {
            fall_after_move(player, vel_y(player));
            return;
        }
        break;
    }
    end_tick(player, fields);
}

// ---- Rising Dragon (50, moveAtckBeowulfRisingDragon 0x4D3590): Rising Sun's release to frame 30, then the uppercut
// jump (vy 32, gravity -1.5) ----
void rising_dragon_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:
        fields->bw_charging = 0;
        clear_speed(player);
        at<float>(player, pf::kMoveVel) = 0.0f;
        ++phase;
        break;
    case 1:
        snap(player);
        if (frame(player) < 30.0f) break;
        play(player, 0x33C, 4, 3.0f);
        phase = 2;
        break;
    case 2:
        snap(player);
        if (frame(player) < 7.0f) break;
        set_jump_stat(player, false);
        vel_y(player) = 32.0f;                                  // RD_Speed_Y
        acc_y(player) = -1.5f;                                  // RD_Add_Y
        phase = 3;
        break;
    case 3:
        if (landed(player)) {
            api->players->set_action_land(player);
            return;
        }
        if (motion_end(player)) {
            fall_after_move(player, vel_y(player));
            return;
        }
        break;
    }
    end_tick(player, fields);
}

// ---- Divine Dragon (51, max 52; moveAtckBeowulfDivineDragon 0x4D3780): a hop (vy 19.6, -1.6), the landing, the big
// jump (vy 37.7, -1.7); turns toward the target throughout. bw_free: the hop's 1-frame air pose has played ----
void divine_dragon_tick(void* player, uint32_t id) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    const bool max = id == bw::kIdDivineMax;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:
        fields->bw_charging = 0;
        clear_speed(player);
        at<float>(player, pf::kMoveVel) = 0.0f;
        at<uint8_t>(player, pf::kFlipCancel) = 1;
        fields->bw_free = 0;
        ++phase;
        break;
    case 1:
        snap(player);
        if (frame(player) < 30.0f) break;
        play(player, max ? 0x32A : 0x35B, 4, 3.0f);
        phase = 2;
        break;
    case 2:
        snap(player);
        if (frame(player) < 7.0f) break;
        se_turn(player);
        set_jump_stat(player, false);
        vel_y(player) = 19.6f;                                  // SRR_Speed_Y + Air_Atck_Common_Add_Y_Spd
        acc_y(player) = -1.6f;
        phase = 3;
        break;
    case 3:
        se_turn(player);
        if (landed(player)) {
            set_land_stat(player, true);
            clear_speed(player);
            play(player, max ? 0x32B : 0x35C, 4, 3.0f);
            fields->bw_free = 0;   // the air pose is done with: Lunar Phase reads the same flag
            phase = 4;
        } else if (motion_end(player) && !fields->bw_free) {
            play(player, max ? 0x32D : 0x35E, 4, 0.0f);       // the 1-frame air pose
            fields->bw_free = 1;
        }
        break;
    case 4:
        se_turn(player);
        snap(player);
        if (frame(player) < 13.0f) break;
        play(player, max ? 0x32C : 0x35D, 4, 3.0f);
        phase = 5;
        break;
    case 5:
        snap(player);
        if (frame(player) < 7.0f) break;
        set_jump_stat(player, false);
        vel_y(player) = 37.7f;                                  // SRR_Speed_Y2 + Air_Atck_Common_Add_Y_Spd
        acc_y(player) = -1.7f;                                  // SRR_Add_Y2
        phase = 6;
        break;
    case 6:
        if (landed(player)) {
            api->players->set_action_land(player);
            return;
        }
        if (motion_end(player)) {
            fall_after_move(player, vel_y(player));
            return;
        }
        break;
    }
    end_tick(player, fields);
}

// ---- Rising Sun (49, moveAtckBeowulfMagmaDrive 0x4D7470): melee held at its free0 (frames 12-22) charges; the release
// hands off by level to Rising Dragon (50), Divine Dragon (51) or its max (52); below Lv1 the plain kick ----
const Charge kRising = {0x33A, {0x332, 0x332, 0x332, 0x332}, {23, 23, 23, 23}, 8, 8, {0x2C, 0x2D, 0x2E}};
constexpr float kRisingReleaseFrame = 23.0f;   // the kick's frame after the charge (and where an uncharged one goes on)

void rising_sun_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:
        land_start(player, 0x332);
        ++phase;
        break;
    case 1:
        snap(player);
        if (window_crossed(player, fields, kSeFree0) && melee_held(player) && no_change_pending(player)) {
            charge_begin(player, fields, kRising);
            phase = 2;
        } else if (!melee_held(player) &&
                   (frame(player) >= kRisingReleaseFrame || window_crossed(player, fields, kSeFree1))) {
            phase = 3;
        } else if (motion_end(player)) {
            footwork(player);
            return;
        }
        break;
    case 2: {
        snap(player);
        const int level = charge_tick(player, fields, kRising);
        if (level < 0) break;
        play(player, 0x332, 4, 3.0f, kRisingReleaseFrame, level == 3 ? 3.0f : 1.0f);
        if (level == 0) {
            phase = 3;
            break;
        }
        const uint32_t next = level == 3 ? bw::kIdDivineMax : level == 2 ? bw::kIdDivine : bw::kIdRisingDragon;
        start_attack(player, next, next == bw::kIdRisingDragon ? &rising_dragon_tick : &divine_dragon_tick);
        return;
    }
    case 3:
        snap(player);
        if (motion_end(player)) {
            footwork(player);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

} // namespace

// ---- Kick 13 (41, moveAtckBeowulfKick13R 0x4D3430): five kicks on the spot (the animation's root motion) ----
void kick13_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:
        land_start(player, 0x30E);
        at<uint8_t>(player, pf::kFlipCancel) = 1;
        // a Kick 13 cancelled into another (set_action_upper also kills the id on every action change: kept in case a
        // restart doesn't pass through it)
        player_fx_end(player, kFxBeowulfGlow);
        player_fx_reg(player, kFxListKick13, kFxBeowulfGlow, true);   // ends with the move
        ++phase;
        break;
    case 1:
        snap(player);
        if (motion_end(player)) {
            player_fx_end(player, kFxBeowulfGlow);
            footwork(player);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

// the rows to the front of his table: add_move_row puts each in front of the ones before, so they go in backwards and
// end up in SE's order (Kick 13 and the commands before the combo, DT before plain, Whirlwind before Left Straight); the
// ticks for every id, the hand-offs (50-52) included
void register_beowulf() {
    for (int index = (int)(sizeof kRows / sizeof kRows[0]) - 1; index >= 0; --index)
        api->players->add_move_row(self, character, kRows[index]);
    for (const Hit& hit : kHits) api->players->add_move(self, character, hit.id, &hit_tick);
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
// SE's jump table (pl030_jump) equals Dante's DX9 one; modes 12 / 13 are copied here (kBwJump: minXZ, maxXZ, adjXZ,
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
// DX9 uPlayer: mJump.type / mode, mPose's angle, the stick's move angle, mDownMaxSpd (the fall's terminal speed)
constexpr uintptr_t kJumpType = 0x16B8, kJumpMode = 0x16BC, kPoseAng = 0x16CC, kMoveAngle = 0x1E24, kDownMaxSpd = 0x2164;
constexpr int kJumpTypeBack = 2, kJumpTypeNeutral = 4;   // JUMP_TYPE_B / V (F 0, L 1, R 3)
constexpr int kJumpModeNormal = 12, kJumpModeHigh = 13;
constexpr int kParamDownMaxSpeed = 103;   // pl_param[103]: the fall's terminal speed (-45)
const JumpData& bw_jump_data(void* player) {
    const int mode = at<int>(player, kJumpMode) == kJumpModeHigh ? 1 : 0;
    int type = at<int>(player, kJumpType);
    if (type < 0 || type > kJumpTypeNeutral) type = kJumpTypeNeutral;
    return kBwJump[mode][type];
}
// uPlayer::setJumpRate (no dash factor: he has no dash)
void bw_set_jump_rate(void* player) {
    const JumpData& data = bw_jump_data(player);
    at<float>(player, pf::kMoveVel) = data.minXZ;
    at<float>(player, pf::kMoveAcc) = data.adjXZ;
    vel_y(player) = data.minY;
    acc_y(player) = data.gravity;
}
void bw_take_off(void* player) {
    bw_set_jump_rate(player);
    api->players->set_action(player, kActBwJumpAir);
}
} // namespace

// slot 150's jump check went to action 6: with Beowulf, the flip instead
void bw_jump_redirect(void* player) {
    if (!in_action(player, kActJump) || held_weapon(player) != wp::kBeowulf) return;
    api->players->set_action(player, kActBwJump);
}

void bw_jump_begin(void* player) {   // action 44
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    switch (phase) {
    case 0: {
        const int type = at<int>(player, kJumpType);
        if (type == kJumpTypeBack) {   // 800, facing the pose's way, moving the other
            play(player, 0x320, 5, 3.0f);
            const float pose_angle = at<float>(player, kPoseAng);
            face(player, pose_angle);
            at<float>(player, pf::kJumpAng) = rad_clamp(pose_angle + 3.14159265f);
        } else if (type == kJumpTypeNeutral) {   // 798
            play(player, 0x31E, 5, 3.0f);
            at<float>(player, pf::kJumpAng) = at<float>(player, pf::kRotTarget);
        } else {   // F / L / R: 799, turning toward the stick (a fifth of the way a tick)
            play(player, 0x31F, 5, 3.0f);
            const float toward = at<float>(player, kMoveAngle);
            rotate_request(player, toward, std::fabs(rad_clamp(at<float>(player, pf::kRotNow) - toward) * 0.2f));
            at<float>(player, pf::kJumpAng) = at<float>(player, pf::kRotTarget);
        }
        at<int>(player, kJumpMode) = kJumpModeNormal;
        clear_speed(player);
        init_jump_begin(player, 0);
        set_jump_stat(player, false);
        ++phase;
        break;
    }
    case 1:
        if (!window_crossed(player, fields, kSeFree0)) {
            if (motion_end(player)) {   // never reached free0: he hasn't left the ground
                footwork(player);
                return;
            }
            break;
        }
        phase = 2;
        [[fallthrough]];   // free1 crossed in the same tick counts
    case 2:
        if (window_crossed(player, fields, kSeFree1)) {   // take-off
            bw_take_off(player);
        } else if (motion_end(player)) {
            footwork(player);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

void bw_jump_air(void* player) {   // action 45
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    if (landed(player)) {
        clear_speed(player);
        at<float>(player, pf::kMoveVel) = 0.0f;
        at<float>(player, pf::kMoveAcc) = 0.0f;
        api->players->set_action_land(player);
        end_tick(player, fields);
        return;
    }
    const float speed_y = vel_y(player);
    const bool jump_held = (at<uint32_t>(player, pf::kBtnOn) & kBtnJump) != 0;
    switch (phase) {
    case 0:
        at<float>(player, kDownMaxSpd) = pl_param(player, kParamDownMaxSpeed, -45.0f);
        if (!jump_held) {
            fields->timer0 = 9.0f;
        } else {   // held: the high flip
            at<int>(player, kJumpMode) = kJumpModeHigh;
            bw_set_jump_rate(player);
            fields->timer0 = 5.0f;
        }
        ++phase;
        break;
    case 1:
        fields->timer0 -= delta(player);
        if (fields->timer0 <= 0.0f) {
            if (!jump_held) acc_y(player) = -10.0f;   // let go early: a short hop
            phase = 2;
        }
        break;
    case 2:
        if (speed_y < 18.5f) {
            acc_y(player) = bw_jump_data(player).gravityDown;
            phase = 3;
        }
        break;
    case 3:
        if (speed_y <= -5.0f) {
            acc_y(player) = fall_gravity(player);
            phase = 4;
        }
        break;
    case 4:
        if (window_crossed(player, fields, kSeFree2)) {   // the landing-ready loop from frame 51
            play(player, motion_word(player), 21, 0.0f, 51.0f);
            phase = 5;
        }
        [[fallthrough]];
    case 5:
        at<float>(player, pf::kMoveVel) *= 0.95f;   // per tick, not by delta (SE's; as tuned)
        break;
    }
    // uPlayer::adjustJumpSpeed(-1): the stick steers him by the jump data's control, then calcSpeedXZ along the jump
    if (at<uint8_t>(player, pf::kStickDir)) {
        const float move_angle = at<float>(player, kMoveAngle), step = bw_jump_data(player).control * delta(player);
        float* position = &at<float>(player, pf::kPos);
        position[0] += std::sin(move_angle) * step;
        position[2] += std::cos(move_angle) * step;
    }
    api->players->calc_speed_xz(player, at<float>(player, pf::kJumpAng));
    end_tick(player, fields);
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
void bw_uv_update(void* player, VergilFields* fields) {
    constexpr int kGlowMaterials[4] = {15, 16, 14, 13};
    constexpr float kRate = 1.0f / 400.0f, kCutFrom = 91.0f / 400.0f, kCutTo = 308.0f / 400.0f, kHeld = 100.0f / 400.0f;
    constexpr float kLevelSpeed[3] = {-5.0f, -10.0f, -20.0f};
    const bool attack = in_action(player, kActAttack);
    const uint32_t attack_id = attack ? at<uint32_t>(player, pf::kAtckId) : 0;
    // the charge loop runs only in a chargeable move: any other action or attack (a cancel out of the charge) ends it
    if (!is_charge_move(attack_id)) fields->bw_charging = 0;
    int first_slot = -1, second_slot = -1;
    float speed = 1.0f;
    bool driven = false;
    switch (attack_id) {
    case bw::kIdLeftStraight: first_slot = 0; driven = fields->bw_charging != 0; break;
    case bw::kIdRightBody: case bw::kIdStraight: case bw::kIdRisingSun: first_slot = 2; driven = fields->bw_charging != 0; break;
    case bw::kIdHyakuretsu: case bw::kIdWhirlwind: first_slot = 1; driven = fields->bw_charging != 0; break;
    case bw::kIdStarfall: first_slot = 3; driven = true; break;
    case bw::kIdKick13: case bw::kIdLunar: case bw::kIdLunarAir: case bw::kIdLunarDt: case bw::kIdLunarAirDt:
        first_slot = 3; second_slot = 1; driven = true; break;
    default: break;
    }
    if (driven && fields->bw_charging) speed = kLevelSpeed[fields->bw_level < 2 ? fields->bw_level : 2];
    const float step = delta(player);
    for (int slot = 0; slot < 4; ++slot) {
        float& scroll = fields->bw_uv[slot];
        if (!driven) {
            scroll += kRate * step;   // SE's reset: frame 0, speed 1
        } else if (slot == first_slot || slot == second_slot) {
            scroll += kRate * speed * step;
            if (scroll >= kCutFrom && scroll <= kCutTo) scroll = speed > 0.0f ? kCutTo : kCutFrom;   // BW_MaterialUVFrameControl
        } else {
            scroll = kHeld;
        }
        while (scroll >= 1.0f) scroll -= 1.0f;
        while (scroll < 0.0f) scroll += 1.0f;
    }
    // by index: Pandora / Lucifer match the material's id byte (+6), which his converted body leaves 0 on every
    // material (checked in the game 2026-12-06)
    for (int slot = 0; slot < 4; ++slot) api->game->set_material_scroll(player, kGlowMaterials[slot], fields->bw_uv[slot]);
}
