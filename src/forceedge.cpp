// forceedge.cpp: Force Edge's coded moves (V5.2; SE uPlayerVergil::moveAtck_FE_*, the brief in Vibed/Vergil/v5_weapons.md):
// Helm Breaker (60), High Time (61) and its jump (62), Stinger on the ground (68, DT 72) and in the air (70, DT 74).
// Skills are all unlocked, so the Lv2 ids and motions; Concentration-scaled values at level 2 (the user's pick).
// Their combo strings (53-58, 65 / 66) are MoveDef files (Albam's generator).
#include "vergil.hpp"

#include <cmath>

namespace {

constexpr float kTurn = 0.41887903f;   // setLockOnTargetAngle's 24 degrees a tick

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

// ---- shared ----
bool melee_held(void* pl) { return (at<uint32_t>(pl, pf::kBtnOn) & 1) != 0; }
bool no_change_pending(void* pl) { return at<int32_t>(pl, 0x1DC0) == at<int32_t>(pl, 0x1DB4); }   // mEnableShortId == mShortId
bool turning(void* pl) { return at<uint8_t>(pl, pf2::kRotIsMove) != 0; }
float& vel_y(void* pl) { return at<float>(pl, pf::kVelY); }
float& acc_y(void* pl) { return at<float>(pl, pf::kAccY); }
bool landed(void* pl) { return vel_y(pl) <= 0.0f && api->players->is_land(pl); }

// a motion on the whole body, the coat following (requestSetMotion forcible: attr, blend frames, first frame)
void play(void* pl, int motion, uint32_t attr, float interp, float start = 0.0f) {
    api->players->set_motion(pl, motion, attr, interp, start, 1.0f);
}

// uPlayer::checkAtckRenda 0x803E80 (esi = the player; al): the mash timers (+0x1F10 the minimum, +0x1F14 / 18 / 1C the
// maximum below rank B / B-A / S and up, +0x1F20 level 1, +0x1F21 the command table index: 1 = CMD_RENDA_SHORT_LV0
// 0x2D, melee) run down by a frame; true while the minimum lasts, then while melee is mashed and the rank's maximum
// lasts (SE checkAtckRenda 0xA049D0, the same fields)
bool check_renda(void* pl) {
    const uintptr_t fn = 0x00803E80;
    uint8_t r = 0;
    __asm {
        pushad
        mov esi, pl
        call fn
        mov r, al
        popad
    }
    return r != 0;
}
// SE uPlayer::setAtckRenda(1, min, max1, max2, max3) (level 1, the melee mash)
void set_renda(void* pl, float min, float max1, float max2, float max3) {
    at<float>(pl, 0x1F10) = min;
    at<float>(pl, 0x1F14) = max1;
    at<float>(pl, 0x1F18) = max2;
    at<float>(pl, 0x1F1C) = max3;
    at<uint8_t>(pl, 0x1F20) = 1;
    at<uint8_t>(pl, 0x1F21) = 1;
}

// uPlayer::requestClearMotionAttribute 0x821400 (eax = the player, dx = the bits; the lower body's controller)
void clear_motion_attr(void* pl, uint32_t bits) {
    const uintptr_t fn = 0x00821400;
    __asm {
        pushad
        mov eax, pl
        mov edx, bits
        call fn
        popad
    }
}

// uPlayer::checkStingerWall 0x804C90 (eax = the player; al): a wall 45 cm up within 100 cm ahead
bool stinger_wall(void* pl) {
    uint8_t r = 0;
    const uintptr_t fn = 0x00804C90;
    __asm {
        pushad
        mov eax, pl
        call fn
        mov r, al
        popad
    }
    return r != 0;
}

// uPlayerSE::moveCheckStingerJump(18, 10, -0.5) (mBase.StingerJump_*): off a ledge ahead (checkStingerJump 0x804020: eax
// = the player, push the yaw; al), the jump's parameters (mSJumpParam +0x1520), setAction(9), moveActStingerJump
// 0x8227E0 this tick. His facing (mRotate.mNow), re-read after the call: an xmm-held float doesn't survive it (the MoveDef
// runner's Rapid Slash jumped at garbage angles that way).
bool stinger_jump(void* pl) {
    const uint32_t yaw_bits = at<uint32_t>(pl, pf::kRotNow);
    uint8_t hit = 0;
    const uintptr_t check = 0x00804020;
    __asm {
        pushad
        mov eax, pl
        push yaw_bits
        call check
        mov hit, al
        popad
    }
    if (hit != 1) return false;
    at<uint32_t>(pl, 0x1530) = at<uint32_t>(pl, pf::kRotNow);   // mAngle
    at<float>(pl, 0x1524) = 18.0f;                               // mSpdZ, mSpdY, mAddY
    at<float>(pl, 0x1528) = 10.0f;
    at<float>(pl, 0x152C) = -0.5f;
    at<uint8_t>(pl, 0x1520) = 1;                                 // mIsValid
    at<uint8_t>(pl, 0x1521) = 0;                                 // mIsEventJump
    for (int i = 0; i < 3; ++i) at<float>(pl, 0x1540 + 4 * i) = at<float>(pl, pf::kPos + 4 * i);
    api->players->set_action(pl, 9);
    const uintptr_t move = 0x008227E0;
    __asm {
        pushad
        mov eax, pl
        call move
        popad
    }
    return true;
}

// ---- Helm Breaker (60; SE moveAtck_FE_Kabuto 0x4D9520) ----
// He hangs (sinking at -0.5) through the wind-up, a ray down picks the tier by the height (< 600 / < 800 / higher:
// Kabuto_H2Height / H3Height), the dive starts at free0 (frame 13) at the tier's speed with gravity -15 (the Lv2 values),
// freezes on frame 18 at free1 with the hit kept on (mMotionSetClsnNoClear) until he lands, then the motion plays out.
// Not ported: the landing sound (requestAttrWpSe 2, sounds are V7).
constexpr int kHelmMotion[3] = {0x45F, 0x460, 0x461};
constexpr float kHelmSpeed[3] = {-2.5f, -4.5f, -9.0f};
constexpr float kHelmGravity = -15.0f, kHelmH2 = 600.0f, kHelmH3 = 800.0f;

void helm_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0: {
        clear_speed(pl);
        acc_y(pl) = -0.5f;
        const float* p = &at<float>(pl, pf::kPos);
        const float to[3] = {p[0], p[1] - 10000.0f, p[2]};
        float hit[3];
        float dist = 1.0e9f;
        if (api->players->line_cast(p, to, 0x40400, hit)) {
            const float dx = hit[0] - p[0], dy = hit[1] - p[1], dz = hit[2] - p[2];
            dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        f->fe_tier = dist < kHelmH2 ? 0 : dist < kHelmH3 ? 1 : 2;
        play(pl, kHelmMotion[f->fe_tier], 4, 3.0f);
        se_turn(pl, kTurn);
        open_cancels(pl);
        at<uint8_t>(pl, 0x20C8) = 1;   // mIsFlipCancel (id 60)
        ++phase;
        break;
    }
    case 1:
        if (se_free(pl, f, 0x12)) {
            vel_y(pl) = kHelmSpeed[f->fe_tier];
            acc_y(pl) = kHelmGravity;
            ++phase;
        }
        break;
    case 2:
        if (se_free(pl, f, 0x13)) {   // the dive pose held, its hit with it
            play(pl, (int)motion_word(pl), 0x15, 0.0f, 18.0f);
            at<uint8_t>(pl, 0x2A38) = 1;   // mMotionSetClsnNoClear: the re-set keeps the collision
            phase = 3;
        }
        [[fallthrough]];   // SE: a short dive can land before free1
    case 3:
        if (landed(pl)) {
            set_land_stat(pl, true);
            vel_y(pl) = acc_y(pl) = 0.0f;
            clear_motion_attr(pl, 0x10);   // the frozen motion plays on
            // SE requestAttrWpSe(2, floor): the landing's floor-material sound from his weapon attribute table (API 22)
            if (api->version >= 22) api->players->sound_floor_weapon(pl);
            phase = 4;
        }
        break;
    case 4:
        if (motion_end(pl)) api->players->set_action_footwork(pl, 10.0f, 1);
        break;
    }
    end_tick(pl, f);
}

// ---- High Time (61; moveAtck_FE_HighTime 0x4DAAB0) and High Time Jump (62; moveAtck_FE_HighTimeJump 0x4D9980) ----
// The motion starts once the lock-on turn is done; near the target (< 55 cm, HighTime_NonTransDist) the motion's root
// translation is off. Melee held from the motion's start to free0 (frame 20, the hit) hands off to the jump: he rises with
// the enemy (40 up, gravity -1.4; the player's -1.5 from free2), which flies by its own High Time reaction (the .atk).
void near_target_rule(void* pl) {
    const uintptr_t t = lock_target(pl, 1, 0);
    const uintptr_t u = t ? *reinterpret_cast<uintptr_t*>(t + 8) : 0;
    bool near = false;
    if (u) {
        const float* p = &at<float>(pl, pf::kPos);
        const float dx = *reinterpret_cast<float*>(u + 0x30) - p[0], dz = *reinterpret_cast<float*>(u + 0x38) - p[2];
        near = dx * dx + dz * dz < 55.0f * 55.0f;
    }
    if (near) api->players->request_motion_attr(pl, 0, 1);
    else clear_motion_attr(pl, 1);
}

void high_time_jump_tick(void* pl, uint32_t);

void high_time_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        snap(pl);
        clear_speed(pl);
        se_turn(pl, kTurn);
        ++phase;
        break;
    case 1:
        if (!turning(pl)) {
            play(pl, 0x40B, 4, 3.0f);
            open_cancels(pl);
            ++phase;
        }
        near_target_rule(pl);
        break;
    case 2:
        if (!melee_held(pl)) {
            phase = 3;
        } else if (se_free(pl, f, 0x12)) {
            if (no_change_pending(pl)) {
                clear_motion_attr(pl, 1);
                api->players->set_action_atck(pl, fe::kIdHighTimeJump);
                high_time_jump_tick(pl, fe::kIdHighTimeJump);
                return;
            }
            phase = 3;
        } else if (motion_end(pl)) {
            api->players->set_action_footwork(pl, 10.0f, 1);
            return;
        }
        near_target_rule(pl);
        break;
    case 3:
        if (motion_end(pl)) {
            api->players->set_action_footwork(pl, 10.0f, 1);
            return;
        }
        near_target_rule(pl);
        break;
    }
    end_tick(pl, f);
}

void high_time_jump_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        clear_speed(pl);
        play(pl, 0x40D, 4, 3.0f);
        open_cancels(pl);
        ++phase;
        break;
    case 1:
        if (se_free(pl, f, 0x12)) {   // frame 2: up
            api->players->request_motion_attr(pl, 0, 1);
            vel_y(pl) = 40.0f;   // HighTimeJump_SpeedY / _Gravity
            acc_y(pl) = -1.4f;
            at<float>(pl, pf::kMoveVel) = at<float>(pl, pf::kMoveAcc) = 0.0f;
            init_jump_begin(pl, 0);
            set_jump_stat(pl, true);
            f->fe_flag0 = 0;
            ++phase;
        }
        break;
    case 2:
        if (landed(pl)) {
            clear_speed(pl);
            api->players->set_action_land(pl);
            return;
        }
        if (motion_end(pl)) {
            api->players->set_action_fall(pl, 8, 20.0f, vel_y(pl), acc_y(pl));
            return;
        }
        if (!f->fe_flag0 && se_free(pl, f, 0x14)) {   // frame 17: the player's gravity
            acc_y(pl) = fall_gravity(pl);
            f->fe_flag0 = 1;
        }
        break;
    }
    end_tick(pl, f);
}

// ---- Stinger (68, DT 72; moveAtck_FE_Stinger 0x4D9F20) ----
// Turn to the target, the start motion (its free0 arms the ledge jump), a dash of Range in Time ticks along his facing
// (Lv2: 350 cm in 7; DT Lv2 at Concentration level 2: 550 in 9) that a wall ends, then the end motion (its free0
// disarms the jump). Melee held through the whole dash goes into Million Stab, which lasts while melee is mashed (SE's).
// Not ported: the DT gauge cost (V6), DT Lv2's hit upgrade.
struct StingerKind { int start, dash, end; float time, range; };
constexpr StingerKind kStinger = {0x40E, 0x40F, 0x410, 7.0f, 350.0f};
constexpr StingerKind kStingerDt = {0x415, 0x416, 0x417, 9.0f, 550.0f};
constexpr int kMillionStab = 0x408;                                   // SE 1032, looped
constexpr float kStabMin = 40.0f, kStabMax[3] = {160.0f, 220.0f, 300.0f};   // Stingee_MinTime, MaxTime1-3

void stinger_tick(void* pl, uint32_t id) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    const StingerKind& k = id == fe::kIdStingerDt ? kStingerDt : kStinger;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    if (phase > 0 && f->fe_flag0 && stinger_jump(pl)) return;
    switch (phase) {
    case 0:
        snap(pl);
        play(pl, k.start, 4, 3.0f);
        clear_speed(pl);
        f->fe_flag0 = 0;
        open_cancels(pl);
        se_turn(pl, kTurn);
        ++phase;
        break;
    case 1:
        if (turning(pl)) break;
        if (se_free(pl, f, 0x12)) f->fe_flag0 = 1;
        if (motion_end(pl)) {
            f->timer0 = k.time;
            at<float>(pl, pf::kMoveVel) = k.range / k.time;
            at<float>(pl, pf::kMoveAcc) = 0.0f;
            play(pl, k.dash, 1, 0.0f);
            ++phase;
        }
        break;
    case 2:
    case 3: {
        if (phase == 2 && !melee_held(pl)) phase = 3;
        f->timer0 -= delta(pl);
        if (f->timer0 >= 0.0f && !stinger_wall(pl)) {
            snap(pl);
            api->players->move_ground(pl, at<float>(pl, pf::kRotNow));
            break;
        }
        at<float>(pl, pf::kMoveVel) = 0.0f;
        clear_speed(pl);
        if (phase == 2 && melee_held(pl) && no_change_pending(pl)) {   // Million Stab (SE setActionAtck 55 +
            // moveAtck_FE_A_Combo_2(true)): 1032 looped while melee is mashed (setAtckRenda(1, MillionStab_MinTime 30,
            // MaxTime1-3 160 / 220 / 300), the minimum then set to MillionStabStingee_MinTime 40), the finish 1033 at
            // the loop's end once the mash stops or the time runs out: our MoveDef finish (0x87). Until 2026-12-05 this
            // was the A combo's version (0x86, a fixed three loops: SE's after six presses in A2), whatever the mash
            f->fe_flag0 = 0;
            play(pl, kMillionStab, 0, 3.0f);
            se_turn(pl, kTurn);
            open_cancels(pl);
            set_renda(pl, kStabMin, kStabMax[0], kStabMax[1], kStabMax[2]);
            phase = 5;
            break;
        }
        play(pl, k.end, 4, 0.0f);
        phase = 4;
        break;
    }
    case 4:
        if (se_free(pl, f, 0x12)) f->fe_flag0 = 0;
        if (motion_end(pl)) {
            api->players->set_action_footwork(pl, 10.0f, 1);
            return;
        }
        break;
    case 5:   // Million Stab
        snap(pl);
        if (!check_renda(pl) && motion_end(pl)) {
            api->players->set_action_atck(pl, fe::kIdMillionStabEnd);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

// ---- air Stinger (70, DT 74; moveAtck_FE_StingerAir 0x4DA400) ----
// He hangs through the start motion (no gravity), turned to the target at once, dashes Range in Time ticks along his
// facing (a wall ends it), then the end motion drifts on (speed x SpeedMag a tick) as he rises a little and falls (SpeedY /
// Gravity); free2 lets him land, the motion's end falls. SE's non-DT one has Range 0 (a stationary stab); the user wants
// it to travel (2026-12-05: "its short distance is a common complaint"; DT Lv1's 80 cm in 5 ticks was "still too
// short"): kAirOurs, DT Lv2's 180 cm in 5 ticks, about 5 m with the drift.
// Ours: the ticks that switch to the dash and to the end also move him (SE moves him on neither: a dead frame between
// the start's root motion, the dash and the drift, which read as a jitter, the user 2026-12-05).
// Not ported: the DT gauge cost at the start (V6), DT Lv2's hit upgrade.
struct AirKind { int start, dash, end; float time, range, mag, speed_y, gravity; };
constexpr AirKind kAirOurs = {0x454, 0x455, 0x456, 5.0f, 180.0f, 0.9f, 1.0f, -0.5f};
constexpr AirKind kAirDt = {0x458, 0x459, 0x45A, 5.0f, 180.0f, 0.95f, 1.5f, -0.3f};

void stinger_air_tick(void* pl, uint32_t id) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    const AirKind& k = id == fe::kIdStingerAirDt ? kAirDt : kAirOurs;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0: {
        play(pl, k.start, 4, 3.0f);
        clear_speed(pl);
        open_cancels(pl);
        float yaw;
        if (lockon_yaw(pl, &yaw)) face(pl, yaw);
        else if (at<uint32_t>(pl, pf::kStickDir)) face(pl, at<float>(pl, pf::kStickYaw));
        ++phase;
        break;
    }
    case 1:
        if (!turning(pl) && motion_end(pl)) {
            f->timer0 = k.time;
            at<float>(pl, pf::kMoveVel) = k.range / k.time;
            at<float>(pl, pf::kMoveAcc) = 0.0f;
            play(pl, k.dash, 1, 0.0f);
            api->players->calc_speed_xz(pl, at<float>(pl, pf::kRotNow));   // ours: no dead frame at the switch
            ++phase;
        }
        break;
    case 2:
        f->timer0 -= delta(pl);
        if (f->timer0 < 0.0f || stinger_wall(pl)) {
            play(pl, k.end, 4, 0.0f);
            vel_y(pl) = k.speed_y;
            acc_y(pl) = k.gravity;
            at<float>(pl, pf::kMoveVel) *= k.mag;                            // ours: phase 3's first step, now
            api->players->calc_speed_xz(pl, at<float>(pl, pf::kRotNow));
            ++phase;
        } else {
            api->players->calc_speed_xz(pl, at<float>(pl, pf::kRotNow));
        }
        break;
    case 3:
        at<float>(pl, pf::kMoveVel) *= k.mag;
        api->players->calc_speed_xz(pl, at<float>(pl, pf::kRotNow));
        if (motion_end(pl)) {
            api->players->set_action_fall(pl, 8, 20.0f, vel_y(pl), 1000000.0f);
            return;
        }
        if (se_free(pl, f, 0x14) && landed(pl)) {
            api->players->set_action_land(pl);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

} // namespace

// setLockOnTargetAngle(1, 0, 0, 0, max, 0): toward the lock-on target, else toward the stick when it's held
static void se_turn_now(void* pl, float max) {
    float yaw;
    if (lockon_yaw(pl, &yaw)) rotate_request(pl, yaw, max);
    else if (at<uint32_t>(pl, pf::kStickDir)) rotate_request(pl, at<float>(pl, pf::kStickYaw), max);
}
// Ours (the user, 2026-12-05: the reversal is "kinda frame perfect", "make it slightly looser"): SE turns once, on the
// move's first tick, so lock-on had to be released and the stick flicked by then; the turn is asked again on the next
// kTurnGrace ticks (turn_grace_update, before the move's tick), so a release or flick that comes a little late counts.
// The MoveDef runner does the same for its lockon_turn stages (kTurnGraceTicks).
constexpr uint8_t kTurnGrace = 3;
void se_turn(void* pl, float max) {
    se_turn_now(pl, max);
    if (VergilFields* f = fields_of(pl)) {
        f->turn_grace = kTurnGrace;
        f->turn_atck = (uint8_t)at<uint32_t>(pl, pf::kAtckId);
    }
}
void turn_grace_update(void* pl, VergilFields* f) {
    if (!f->turn_grace) return;
    --f->turn_grace;
    if (at<int>(pl, pf::kAction) != 12 || (uint8_t)at<uint32_t>(pl, pf::kAtckId) != f->turn_atck) {
        f->turn_grace = 0;
        return;
    }
    se_turn_now(pl, kTurn);
}

// the event window `bit` crossed since last tick on the playing motion (a new motion counts from its start)
void begin_tick(void* pl, VergilFields* f) {
    const uint32_t m = motion_word(pl);
    if (m != f->fe_motion) {
        f->fe_motion = (uint16_t)m;
        f->cut_prev_frame = 0.0f;
    }
}
int se_free(void* pl, VergilFields* f, uint8_t bit) {
    const SeWindow* w = se_window(motion_word(pl), bit, frame(pl), f->cut_prev_frame);
    return w ? (w->work ? w->work : 1) : 0;
}
void end_tick(void* pl, VergilFields* f) { f->cut_prev_frame = frame(pl); }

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
