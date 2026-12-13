// forceedge.cpp: Force Edge's coded moves (V5.2; SE uPlayerVergil::moveAtck_FE_*, the brief in Vibed/Vergil/v5_weapons.md):
// Helm Breaker (60), High Time (61) and its jump (62), Stinger on the ground (68, DT 72) and in the air (70, DT 74).
// Skills are all unlocked, so the Lv2 ids and motions; Concentration-scaled values at level 2 (the user's pick).
// Their combo strings (53-58, 65 / 66) are MoveDef files (Albam's generator).
#include "vergil.hpp"

#include <cmath>

namespace {

// rows (SE atckDefTbl 0x1242AF8, verbatim): attr, id, info, command kind, command, weapon 0xC (Force Edge), style, etc,
// as, cancel words. Helm Breaker = Force Edge's air melee (C_NORM0 or C_ALL); High Time = lock-on + back + melee, Stinger
// = lock-on + forward + melee (commands 4 / 3, the C_COMMAND window). etc 13 = the sword isn't thrown, 15 = also not in
// A combo 3 (55), 16 = 15 in DT, 17 = 13 in DT (check_atck_etc).
const uint32_t kRows[][14] = {
    {0, fe::kIdHelm, 3, 0, 0, 0xC, 0xFFFFFFFF, 0xD, 2, 1, 0, 0, 0, 0x07000005},
    {2, fe::kIdHighTime, 7, 1, 4, 0xC, 0xFFFFFFFF, 0xD, 1, 0x03000001, 0, 0, 0, 0},
    {2, fe::kIdStingerAir, 7, 1, 3, 0xC, 0xFFFFFFFF, 0xD, 2, 0x03000001, 0, 0, 0, 0},
    {2, fe::kIdStingerAirDt, 7, 1, 3, 0xC, 0xFFFFFFFF, 0x11, 2, 0x03000001, 0, 0, 0, 0},
    {2, fe::kIdStinger, 7, 1, 3, 0xC, 0xFFFFFFFF, 0xF, 1, 0x03000001, 0, 0, 0, 0},
    {2, fe::kIdStingerDt, 7, 1, 3, 0xC, 0xFFFFFFFF, 0x10, 1, 0x03000001, 0, 0, 0, 0},
};


// motion attribute bits (requestSetMotionAttribute / requestClearMotionAttribute): 1 = the root translation off,
// 0x10 = the motion frozen
constexpr uint32_t kMotAttrNoRootMove = 0x1, kMotAttrFreeze = 0x10;
constexpr uint32_t kGroundCastFilter = 0x40400;   // line_cast's filter for the floor under Helm Breaker
// SE's mBase.StingerJump_*: the ledge jump's speeds (cm a frame) and gravity (uPlayerSE::moveCheckStingerJump)
constexpr float kStingerJumpSpeedXz = 18.0f, kStingerJumpSpeedY = 10.0f, kStingerJumpAddY = -0.5f;
// the game calls (dmc4_hook API 24, sdk/PlayerCalls)
void clear_motion_attr(void* player, uint32_t bits) { api->players->clear_motion_attr(player, bits); }
bool stinger_wall(void* player) { return api->players->stinger_wall(player) != 0; }
bool stinger_jump(void* player) {
    return api->players->stinger_jump(player, kStingerJumpSpeedXz, kStingerJumpSpeedY, kStingerJumpAddY) != 0;
}
// SE uPlayer::setAtckRenda(1, min, max ...) / checkAtckRenda: the melee mash (level 1)
void set_renda(void* player, float min_time, float max_low, float max_mid, float max_high) {
    api->players->renda_set(player, 1, min_time, max_low, max_mid, max_high);
}
bool check_renda(void* player) { return api->players->renda_check(player) != 0; }

// ---- Helm Breaker (60; SE moveAtck_FE_Kabuto 0x4D9520) ----
// He hangs (sinking at -0.5) through the wind-up, a ray down picks the tier by the height (< 600 / < 800 / higher:
// Kabuto_H2Height / H3Height), the dive starts at free0 (frame 13) at the tier's speed with gravity -15 (the Lv2 values),
// freezes on frame 18 at free1 with the hit kept on (mMotionSetClsnNoClear) until he lands (SE's floor-material landing
// sound), then the motion plays out.
constexpr int kHelmMotion[3] = {0x45F, 0x460, 0x461};
constexpr float kHelmSpeed[3] = {-2.5f, -4.5f, -9.0f};
constexpr float kHelmGravity = -15.0f, kHelmH2 = 600.0f, kHelmH3 = 800.0f;
constexpr float kHelmHangGravity = -0.5f, kHelmFreezeFrame = 18.0f, kHelmRayLength = 10000.0f;

void helm_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0: {
        clear_speed(player);
        acc_y(player) = kHelmHangGravity;
        const float* position = unit_pos(player);
        const float below[3] = {position[0], position[1] - kHelmRayLength, position[2]};
        float floor_hit[3];
        float height = 1.0e9f;
        if (api->players->line_cast(position, below, kGroundCastFilter, floor_hit)) {
            const float drop[3] = {floor_hit[0] - position[0], floor_hit[1] - position[1], floor_hit[2] - position[2]};
            height = length3(drop);
        }
        fields->fe_tier = height < kHelmH2 ? 0 : height < kHelmH3 ? 1 : 2;
        play(player, kHelmMotion[fields->fe_tier], 4, 3.0f);
        se_turn(player);
        open_cancels(player);
        at<uint8_t>(player, pf::kFlipCancel) = 1;   // mIsFlipCancel (id 60)
        ++phase;
        break;
    }
    case 1:
        if (window_crossed(player, fields, kSeFree0)) {
            vel_y(player) = kHelmSpeed[fields->fe_tier];
            acc_y(player) = kHelmGravity;
            ++phase;
        }
        break;
    case 2:
        if (window_crossed(player, fields, kSeFree1)) {   // the dive pose held, its hit with it
            play(player, (int)motion_word(player), 0x15, 0.0f, kHelmFreezeFrame);
            at<uint8_t>(player, pf::kMotionKeepClsn) = 1;   // mMotionSetClsnNoClear: the re-set keeps the collision
            phase = 3;
        }
        [[fallthrough]];   // SE: a short dive can land before free1
    case 3:
        if (landed(player)) {
            set_land_stat(player, true);
            vel_y(player) = acc_y(player) = 0.0f;
            clear_motion_attr(player, kMotAttrFreeze);   // the frozen motion plays on
            // SE requestAttrWpSe(2, floor): the landing's floor-material sound from his weapon attribute table (API 22)
            api->players->sound_floor_weapon(player);
            phase = 4;
        }
        break;
    case 4:
        if (motion_end(player)) api->players->set_action_footwork(player, 10.0f, 1);
        break;
    }
    end_tick(player, fields);
}

// ---- High Time (61; moveAtck_FE_HighTime 0x4DAAB0) and High Time Jump (62; moveAtck_FE_HighTimeJump 0x4D9980) ----
// The motion starts once the lock-on turn is done; near the target (< 55 cm, HighTime_NonTransDist) the motion's root
// translation is off. Melee held from the motion's start to free0 (frame 20, the hit) hands off to the jump: he rises with
// the enemy (40 up, gravity -1.4; the player's -1.5 from free2), which flies by its own High Time reaction (the .atk).
constexpr float kHighTimeNear = 55.0f;
constexpr float kHighTimeJumpSpeedY = 40.0f, kHighTimeJumpGravity = -1.4f;   // HighTimeJump_SpeedY / _Gravity

void near_target_rule(void* player) {
    void* target = lock_pick(player, true, false).unit;
    const bool near = target && dist_xz(unit_pos(player), unit_pos(target)) < kHighTimeNear;
    if (near) api->players->request_motion_attr(player, 0, kMotAttrNoRootMove);
    else clear_motion_attr(player, kMotAttrNoRootMove);
}

void high_time_jump_tick(void* player, uint32_t);

void high_time_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:
        snap(player);
        clear_speed(player);
        se_turn(player);
        ++phase;
        break;
    case 1:
        if (!turning(player)) {
            play(player, 0x40B, 4, 3.0f);
            open_cancels(player);
            ++phase;
        }
        near_target_rule(player);
        break;
    case 2:
        if (!melee_held(player)) {
            phase = 3;
        } else if (window_crossed(player, fields, kSeFree0)) {
            if (no_change_pending(player)) {
                clear_motion_attr(player, kMotAttrNoRootMove);
                start_attack(player, fe::kIdHighTimeJump, &high_time_jump_tick);
                return;
            }
            phase = 3;
        } else if (motion_end(player)) {
            api->players->set_action_footwork(player, 10.0f, 1);
            return;
        }
        near_target_rule(player);
        break;
    case 3:
        if (motion_end(player)) {
            api->players->set_action_footwork(player, 10.0f, 1);
            return;
        }
        near_target_rule(player);
        break;
    }
    end_tick(player, fields);
}

void high_time_jump_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:
        clear_speed(player);
        play(player, 0x40D, 4, 3.0f);
        open_cancels(player);
        ++phase;
        break;
    case 1:
        if (window_crossed(player, fields, kSeFree0)) {   // frame 2: up
            api->players->request_motion_attr(player, 0, kMotAttrNoRootMove);
            vel_y(player) = kHighTimeJumpSpeedY;
            acc_y(player) = kHighTimeJumpGravity;
            at<float>(player, pf::kMoveVel) = at<float>(player, pf::kMoveAcc) = 0.0f;
            init_jump_begin(player, 0);
            set_jump_stat(player, true);
            fields->fe_flag0 = 0;
            ++phase;
        } else if (motion_end(player)) {   // a failsafe: the motion ended without its free0, so he never rose
            footwork_or_fall(player, 10.0f);
            return;
        }
        break;
    case 2:
        if (landed(player)) {
            clear_speed(player);
            api->players->set_action_land(player);
            return;
        }
        if (motion_end(player)) {
            api->players->set_action_fall(player, kJumpAtckAfter, 20.0f, vel_y(player), acc_y(player));
            return;
        }
        if (!fields->fe_flag0 && window_crossed(player, fields, kSeFree2)) {   // frame 17: the player's gravity
            acc_y(player) = fall_gravity(player);
            fields->fe_flag0 = 1;
        }
        break;
    }
    end_tick(player, fields);
}

// ---- Stinger (68, DT 72; moveAtck_FE_Stinger 0x4D9F20) ----
// Turn to the target, the start motion (its free0 arms the ledge jump), a dash of Range in Time ticks along his facing
// (Lv2: 350 cm in 7; DT Lv2 at Concentration level 2: 550 in 9) that a wall ends, then the end motion (its free0
// disarms the jump). Melee held through the whole dash goes into Million Stab, which lasts while melee is mashed (SE's).
// Not ported: the DT gauge cost, DT Lv2's hit upgrade.
struct StingerKind { int start, dash, end; float time, range; };
constexpr StingerKind kStinger = {0x40E, 0x40F, 0x410, 7.0f, 350.0f};
constexpr StingerKind kStingerDt = {0x415, 0x416, 0x417, 9.0f, 550.0f};
constexpr int kMillionStab = 0x408;                                   // SE 1032, looped
constexpr float kStabMin = 40.0f, kStabMax[3] = {160.0f, 220.0f, 300.0f};   // Stingee_MinTime, MaxTime1-3

void stinger_tick(void* player, uint32_t id) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    const StingerKind& kind = id == fe::kIdStingerDt ? kStingerDt : kStinger;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    if (phase > 0 && fields->fe_flag0 && stinger_jump(player)) return;
    switch (phase) {
    case 0:
        snap(player);
        play(player, kind.start, 4, 3.0f);
        clear_speed(player);
        fields->fe_flag0 = 0;
        open_cancels(player);
        se_turn(player);
        ++phase;
        break;
    case 1:
        // free0 arms the ledge jump while he still turns too (checked after the turn, a window passed in it was lost)
        if (window_crossed(player, fields, kSeFree0)) fields->fe_flag0 = 1;
        if (turning(player)) break;
        if (motion_end(player)) {
            fields->timer0 = kind.time;
            at<float>(player, pf::kMoveVel) = kind.range / kind.time;
            at<float>(player, pf::kMoveAcc) = 0.0f;
            play(player, kind.dash, 1, 0.0f);
            ++phase;
        }
        break;
    case 2:
    case 3: {
        if (phase == 2 && !melee_held(player)) phase = 3;
        fields->timer0 -= delta(player);
        if (fields->timer0 >= 0.0f && !stinger_wall(player)) {
            snap(player);
            api->players->move_ground(player, at<float>(player, pf::kRotNow));
            break;
        }
        at<float>(player, pf::kMoveVel) = 0.0f;
        clear_speed(player);
        if (phase == 2 && melee_held(player) && no_change_pending(player)) {   // Million Stab (SE setActionAtck 55 +
            // moveAtck_FE_A_Combo_2(true)): 1032 looped while melee is mashed (setAtckRenda(1, MillionStab_MinTime 30,
            // MaxTime1-3 160 / 220 / 300), the minimum then set to MillionStabStingee_MinTime 40), the finish 1033 at
            // the loop's end once the mash stops or the time runs out: our MoveDef finish (0x87). Until 2026-12-05 this
            // was the A combo's version (0x86, a fixed three loops: SE's after six presses in A2), whatever the mash
            fields->fe_flag0 = 0;
            play(player, kMillionStab, 0, 3.0f);
            se_turn(player);
            open_cancels(player);
            set_renda(player, kStabMin, kStabMax[0], kStabMax[1], kStabMax[2]);
            phase = 5;
            break;
        }
        play(player, kind.end, 4, 0.0f);
        phase = 4;
        break;
    }
    case 4:
        if (window_crossed(player, fields, kSeFree0)) fields->fe_flag0 = 0;
        if (motion_end(player)) {
            api->players->set_action_footwork(player, 10.0f, 1);
            return;
        }
        break;
    case 5:   // Million Stab
        snap(player);
        if (!check_renda(player) && motion_end(player)) {
            api->players->set_action_atck(player, fe::kIdMillionStabEnd);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

// ---- air Stinger (70, DT 74; moveAtck_FE_StingerAir 0x4DA400) ----
// He hangs through the start motion (no gravity), turned to the target at once, dashes Range in Time ticks along his
// facing (a wall ends it), then the end motion drifts on (speed x SpeedMag a tick) as he rises a little and falls (SpeedY /
// Gravity); free2 lets him land, the motion's end falls. SE's non-DT one has Range 0 (a stationary stab); the user wants
// it to travel (2026-12-05: "its short distance is a common complaint"; DT Lv1's 80 cm in 5 ticks was "still too
// short"): kAirOurs, DT Lv2's 180 cm in 5 ticks, about 5 m with the drift.
// Ours: the ticks that switch to the dash and to the end also move him (SE moves him on neither: a dead frame between
// the start's root motion, the dash and the drift, which read as a jitter, the user 2026-12-05).
// The drift's x SpeedMag is per tick, not scaled by delta (as SE's; tuned in the game).
// Not ported: the DT gauge cost at the start, DT Lv2's hit upgrade.
struct AirKind { int start, dash, end; float time, range, mag, speed_y, gravity; };
constexpr AirKind kAirOurs = {0x454, 0x455, 0x456, 5.0f, 180.0f, 0.9f, 1.0f, -0.5f};
constexpr AirKind kAirDt = {0x458, 0x459, 0x45A, 5.0f, 180.0f, 0.95f, 1.5f, -0.3f};

void stinger_air_tick(void* player, uint32_t id) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    const AirKind& kind = id == fe::kIdStingerAirDt ? kAirDt : kAirOurs;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0: {
        play(player, kind.start, 4, 3.0f);
        clear_speed(player);
        open_cancels(player);
        float yaw;
        if (lockon_yaw(player, &yaw)) face(player, yaw);
        else if (at<uint32_t>(player, pf::kStickDir)) face(player, at<float>(player, pf::kStickYaw));
        ++phase;
        break;
    }
    case 1:
        if (!turning(player) && motion_end(player)) {
            fields->timer0 = kind.time;
            at<float>(player, pf::kMoveVel) = kind.range / kind.time;
            at<float>(player, pf::kMoveAcc) = 0.0f;
            play(player, kind.dash, 1, 0.0f);
            api->players->calc_speed_xz(player, at<float>(player, pf::kRotNow));   // ours: no dead frame at the switch
            ++phase;
        }
        break;
    case 2:
        fields->timer0 -= delta(player);
        if (fields->timer0 < 0.0f || stinger_wall(player)) {
            play(player, kind.end, 4, 0.0f);
            vel_y(player) = kind.speed_y;
            acc_y(player) = kind.gravity;
            at<float>(player, pf::kMoveVel) *= kind.mag;                             // ours: phase 3's first step, now
            api->players->calc_speed_xz(player, at<float>(player, pf::kRotNow));
            ++phase;
        } else {
            api->players->calc_speed_xz(player, at<float>(player, pf::kRotNow));
        }
        break;
    case 3:
        at<float>(player, pf::kMoveVel) *= kind.mag;
        api->players->calc_speed_xz(player, at<float>(player, pf::kRotNow));
        if (motion_end(player)) {
            fall_after_move(player, vel_y(player));
            return;
        }
        if (window_crossed(player, fields, kSeFree2) && landed(player)) {
            api->players->set_action_land(player);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

} // namespace

// rows to the front of his table in this order, so the DT ground Stinger is tried first and Helm Breaker last (SE's
// order: DT before plain, commands before the plain air melee); the ticks for every id, 62 (no row) included
void register_force_edge() {
    for (const auto& row : kRows) api->players->add_move_row(self, character, row);
    api->players->add_move(self, character, fe::kIdHelm, &helm_tick);
    api->players->add_move(self, character, fe::kIdHighTime, &high_time_tick);
    api->players->add_move(self, character, fe::kIdHighTimeJump, &high_time_jump_tick);
    api->players->add_move(self, character, fe::kIdStinger, &stinger_tick);
    api->players->add_move(self, character, fe::kIdStingerDt, &stinger_tick);
    api->players->add_move(self, character, fe::kIdStingerAir, &stinger_air_tick);
    api->players->add_move(self, character, fe::kIdStingerAirDt, &stinger_air_tick);
}

// SE moveAtck_FE_B_Combo_1's loop phase calls setLockOnTargetAngle(1, 0, 0, 0, 0.1, 0) every tick: the spin turns toward
// the lock-on target, or the stick without one, 0.1 rad a tick. The MoveDef file turns only at its start (lockon_turn),
// so the spin couldn't be steered (the user, 2026-12-14: "SE lets you steer it")
constexpr float kComboBLoopTurn = 0.1f;
void fe_combo_b_steer(void* pl) {
    if (!in_action(pl, kActAttack) || at<uint32_t>(pl, pf::kAtckId) != fe::kIdComboBLoop) return;
    float yaw;
    if (held_lockon_yaw(pl, &yaw)) rotate_request(pl, yaw, kComboBLoopTurn);
    else if (at<uint8_t>(pl, pf::kStickLevel)) rotate_request(pl, at<float>(pl, pf::kStickYaw), kComboBLoopTurn);
}
