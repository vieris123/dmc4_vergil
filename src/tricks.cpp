// tricks.cpp: the tricks (V3 M3; SE uPlayerVergil::moveAct_AirTrick_*).
#include "vergil.hpp"

namespace {
// Trick Side's heading turns, radians a tick (per tick as SE's, not scaled by the delta): 3 degrees during the warp,
// 1 degree back during the arrival's slide
constexpr float kSideWarpTurn = 0.052359879f, kSideSlideTurn = 0.017453292f;
constexpr float kDegToRad = 0.0174532925f;
// SE cAirTrickCtrl: the arrival is this far short of the target's point (cm)
constexpr float kArrivalShort = 100.0f;
// Trick Up's ceiling test: rays from 50 cm up, 130 cm of head room kept, at least 10 cm of rise
constexpr float kUpRayStart = 50.0f, kUpHeadRoom = 130.0f, kUpMinRoom = 10.0f;
// Trick Down's air drop: frames past its step before it gives up on landing and falls
constexpr float kDownAirDropExtra = 30.0f;
// the body collision manager's weight types (body_weight)
constexpr int32_t kWeightNone = -1, kWeightMiddle0 = 5;

// the lock-on target the lock-on holds now and its point, read only (API 19 lockon_current); before API 19 the game's
// getLockOnTarget, which picks a target as a side effect
void* held_lockon_target(void* player, float point[3]) {
    return api->players->lockon_current(player, point);
}

// the trick's aim: SE's is the target's lock-on point every tick; ours trails it (trick_lag_update)
bool lagged_point(VergilFields* fields, void* target, float out[3]) {
    if (!target || fields->lag_target != target) return false;
    std::memcpy(out, fields->lag_point, sizeof fields->lag_point);
    return true;
}

// a trick's step along `yaw`: in the air at his height (no gravity, as the air trick hangs), on the ground along the
// floor with the ground snap
void trick_move(void* player, bool air, float yaw) {
    if (air) {
        api->players->calc_speed_xz(player, yaw);
        vel_y(player) = 0.0f;
        acc_y(player) = 0.0f;
    } else {
        snap(player);
        api->players->move_ground(player, yaw);
    }
}
}

// every tick (slots.cpp move_player_before): the lock-on target's trailing position, reset when the target changes
void trick_lag_update(void* pl, VergilFields* f) {
    float target_point[3];
    // the held target, read only (API 19): lockon_target asks the game's getLockOnTarget(1, ...), which picks a target
    // as a side effect; every tick without lock-on it broke Trick Up (2026-12-06), with lock-on held the target switch
    // while moving (the user, 2026-12-12: "you can't switch locked on enemy while moving")
    void* target = lock_held(pl) ? held_lockon_target(pl, target_point) : nullptr;
    if (!target || target != f->lag_target) {
        f->lag_target = target;
        if (target) std::memcpy(f->lag_point, target_point, sizeof f->lag_point);
        return;
    }
    const float share = 1.0f - std::pow(trick::kLagKeep, delta(pl));
    for (int axis = 0; axis < 3; ++axis) f->lag_point[axis] += (target_point[axis] - f->lag_point[axis]) * share;
}

// cAirTrickCtrl::updateTargetPos: the arrival point, every tick of the warp. The aim follows the trick's target while the
// game's lock-on (getLockOnTarget, as SE's) still gives it, and stays where it was when it doesn't. The warp lasts a few
// frames, so asking the game here doesn't keep the player from switching targets. The side offset is fixed on the first
// call (SE's beginAction clears mGround first), so it is always OffsetZAir: 100 + 85 cm short of the target, 150 cm
// below its point.
void trick_point(void* pl, VergilFields* f, bool first, float out[3]) {
    float target_point[3];
    if (f->trick_target && api->players->lockon_target(pl, target_point) == f->trick_target)
        if (!lagged_point(f, f->trick_target, f->trick_point)) std::memcpy(f->trick_point, target_point, sizeof target_point);
    const float* position = unit_pos(pl);
    const float* point = f->trick_point;
    const float to_point[3] = {point[0] - position[0], point[1] - position[1], point[2] - position[2]};
    const float distance = length3(to_point);
    const float dir_x = distance > 1e-4f ? to_point[0] / distance : 0.0f, dir_z = distance > 1e-4f ? to_point[2] / distance : 0.0f;
    const float base_x = point[0] - dir_x * kArrivalShort, base_z = point[2] - dir_z * kArrivalShort;
    if (first) {
        const float offset_x = position[0] - base_x, offset_z = position[2] - base_z;
        const float offset_length = std::sqrt(offset_x * offset_x + offset_z * offset_z);
        const float scale = (offset_length > 1e-4f ? 1.0f / offset_length : 0.0f) * trick::kOffsetZAir;
        f->trick_offset[0] = offset_x * scale;
        f->trick_offset[2] = offset_z * scale;
    }
    out[0] = base_x + f->trick_offset[0];
    out[1] = point[1] + trick::kOffsetY;
    out[2] = base_z + f->trick_offset[2];
}

// the tricks' state functions, SE's physics (Vibed/Vergil/se_physics.md "tricks", numbers from the SE IDB)
void air_trick(void* pl) {   // action 36, SE moveAct_AirTrick_Normal 0x4D2530
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    float arrival[3];
    switch (phase) {
    case 0: {
        play(pl, trick::kAirStart, 4, 3.0f);
        set_atck_id(pl, 0);
        f->trick_target = api->players->lockon_target(pl, f->trick_point);   // the move's start: the game picks
        if (!f->trick_target) {
            footwork_or_fall(pl, 10.0f);
            return;
        }
        lagged_point(f, f->trick_target, f->trick_point);
        trick_point(pl, f, true, arrival);
        f->trick_yaw = api->players->target_angle(pl, f->trick_point);
        rotate_request(pl, f->trick_yaw, trick::kTurnStart);
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        clear_speed(pl);
        set_jump_stat(pl, false);
        init_jump_begin(pl, 0);   // SE initJumpBegin(JUMP_NORM_BEGIN): a new air time, wall jumps / hikes refilled
        f->timer0 = trick::kWarpFrame;
        // SE's cAirTrickCtrl limit frame (AirTrick_LimitFrame 20): set as SE does but nothing reads it, so the limit
        // isn't enforced (not ported)
        f->timer1 = trick::kLimitFrame;
        restart_windows(f);
        ++phase;
        break;
    }
    case 1: {
        f->timer0 -= delta(pl);
        if (!window_crossed(pl, f, kSeFree0) && f->timer0 > 0.0f) break;   // free0 (0x500 frame 4) or the warp frames
        set_jump_stat(pl, false);
        trick_point(pl, f, false, arrival);
        const float* position = unit_pos(pl);
        // checkSetGround: a target he stands level with (the point, 150 cm below its lock-on point, within 200 cm)
        const bool to_ground = landed(pl) && std::fabs(arrival[1] - position[1]) < trick::kGroundY;
        at<uint32_t>(pl, pf::kYoyaku) = 0;
        at<float>(pl, pf::kMoveVel) = dist_xz(position, arrival) / trick::kWarpFrame;
        at<float>(pl, pf::kMoveAcc) = 0.0f;
        if (to_ground) snap(pl);
        else vel_y(pl) = (arrival[1] - position[1]) / trick::kWarpFrame;
        f->timer0 = trick::kWarpFrame;
        api->players->request_motion_attr(pl, 0, 1);
        body_weight(pl, kWeightNone);   // SE: no body push for the warp (passes through enemies)
        ++phase;
        break;
    }
    case 2: {
        body_weight(pl, kWeightNone);
        trick_point(pl, f, false, arrival);
        const float* position = unit_pos(pl);
        const float rise = arrival[1] - position[1];
        const float rest = dist_xz(position, arrival);
        if (at<float>(pl, pf::kMoveVel) > rest) at<float>(pl, pf::kMoveVel) = rest;   // no overshoot
        float& speed_y = vel_y(pl);
        if ((speed_y > 0.0f && speed_y > rise) || (speed_y < 0.0f && std::fabs(speed_y) > std::fabs(rise))) speed_y = rise;
        api->players->calc_speed_xz(pl, api->players->target_angle(pl, arrival));
        f->timer0 -= delta(pl);
        if (f->timer0 >= 0.0f) break;   // SE ends when the timer is below 0: 6 moving ticks for WarpFrame 5
        body_weight(pl, kWeightMiddle0);
        clear_speed(pl);
        at<float>(pl, pf::kMoveVel) = 0.0f;
        f->trick_wait = trick::kNextWait;
        const bool on_ground = landed(pl);
        if (on_ground) set_land_stat(pl, true);
        play(pl, on_ground ? trick::kAirLand : trick::kAirAir, 4, 3.0f);
        float yaw;
        if (lockon_yaw(pl, &yaw)) rotate_request(pl, yaw, trick::kTurnLockOn);   // once, at the arrival
        open_cancels(pl);
        ++phase;
        break;
    }
    case 3:
        clear_speed(pl);   // he hangs (no gravity) until the motion ends
        if (motion_end(pl)) footwork_or_fall(pl, 10.0f);
        break;
    }
    end_tick(pl, f);
}

// action 37, SE moveAct_AirTrick_GrimTrick 0x4D1FD0: the air trick to a Grim Grip (a uStageSetSnatch the lock-on holds).
// Not a warp: he turns to the grip, plays 0x500, and at its free0 flies at the grip at a speed set by the distance
// (GrimTrick_SpeedMin 35 at DistMin 500 cm to SpeedMax 75 at DistMax 3500, over GrimTrick_Frame 10 frames' direction),
// until he has passed it (the grip behind his last tick's movement), then 0x502 and the fall (ATCK_AFTER, 20 frames,
// the player's gravity; SE keeps GrimTrick_SpeedMag 0.95 of the speed, ours fall_after_move's 0.98). A landing ends it
// once its grace is over (1 frame, 8 when he flies downward). Not ported: SE's mAfterHellBoundCnt (no inertia for two
// actions after it; se_physics.md)
constexpr uintptr_t kExceptCalcPos = 0x20B8, kFrameCounter = 0x20B4;   // uPlayer mIsExceptCalcPos / mFrameCntr
void grim_trick(void* pl) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    constexpr float kSpeedMax = 75.0f, kSpeedMin = 35.0f, kDistMax = 3500.0f, kDistMin = 500.0f, kFrame = 10.0f;
    constexpr float kGraceUp = 1.0f, kGraceDown = 8.0f, kTiny = 1.1920929e-7f;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    const float* position = unit_pos(pl);
    switch (phase) {
    case 0: {
        f->trick_target = api->players->lockon_target(pl, f->trick_point);
        if (!f->trick_target) { footwork_or_fall(pl, 10.0f); return; }
        f->trick_yaw = api->players->target_angle(pl, f->trick_point);
        rotate_request(pl, f->trick_yaw, trick::kTurnStart);
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        clear_speed(pl);
        set_jump_stat(pl, false);
        at<uint8_t>(pl, kExceptCalcPos) = 1;   // SE: mIsExceptCalcPos = true, mFrameCntr = 0 (calcPosition's half-step mode)
        at<float>(pl, kFrameCounter) = 0.0f;
        ++phase;
        break;
    }
    case 1:
        vel_y(pl) = 0.0f;
        acc_y(pl) = 0.0f;
        if (turning(pl)) break;
        play(pl, trick::kAirStart, 4, 3.0f);
        restart_windows(f);
        at<uint8_t>(pl, pf::kCancelGate) = 1;
        ++phase;
        break;
    case 2: {
        vel_y(pl) = 0.0f;
        acc_y(pl) = 0.0f;
        if (!window_crossed(pl, f, kSeFree0)) break;
        set_jump_stat(pl, false);
        const float to_grip[3] = {f->trick_point[0] - position[0], f->trick_point[1] - position[1], f->trick_point[2] - position[2]};
        const float distance = length3(to_grip);
        if (distance < kTiny) { footwork_or_fall(pl, 10.0f); return; }
        // SE's speed: the distance's place between DistMin and DistMax, as a speed between SpeedMin and SpeedMax
        const float speed = (kSpeedMax - kSpeedMin) / (kDistMax - kDistMin) * (distance - kDistMin) + kSpeedMin;
        const float scale = speed / distance;   // SE: (speed) / (distance / Frame), on the per-frame step distance / Frame
        for (int axis = 0; axis < 3; ++axis) f->grim_vel[axis] = to_grip[axis] * scale;
        at<float>(pl, pf::kMoveVel) = std::sqrt(f->grim_vel[0] * f->grim_vel[0] + f->grim_vel[2] * f->grim_vel[2]);
        at<float>(pl, pf::kMoveAcc) = 0.0f;
        at<float>(pl, pf::kVelX) = f->grim_vel[0];
        vel_y(pl) = f->grim_vel[1];
        at<float>(pl, pf::kVelZ) = f->grim_vel[2];
        acc_y(pl) = 0.0f;
        api->players->request_motion_attr(pl, 0, 1);
        f->timer0 = kFrame;
        f->timer1 = vel_y(pl) < 0.0f ? kGraceDown : kGraceUp;
        std::memcpy(f->grim_prev, position, sizeof f->grim_prev);
        ++phase;
        break;
    }
    case 3: {
        const float moved[3] = {position[0] - f->grim_prev[0], position[1] - f->grim_prev[1], position[2] - f->grim_prev[2]};
        const float ahead[3] = {f->trick_point[0] - f->grim_prev[0], f->trick_point[1] - f->grim_prev[1],
                                f->trick_point[2] - f->grim_prev[2]};
        const bool flying = length3(moved) >= kTiny || f->timer1 >= kTiny;
        const bool short_of_it = length3(ahead) >= kTiny &&
                                 ahead[0] * moved[0] + ahead[1] * moved[1] + ahead[2] * moved[2] >= 0.0f;
        std::memcpy(f->grim_prev, position, sizeof f->grim_prev);
        if (flying && short_of_it) {
            if (vel_y(pl) <= 0.0f && api->players->is_land(pl) && f->timer1 < kTiny) {
                api->players->set_action_land(pl);
                return;
            }
            at<float>(pl, pf::kVelX) = f->grim_vel[0];   // SE: calcSpeedXZ along mJump.moveAng, vel.y kept: a straight line
            vel_y(pl) = f->grim_vel[1];
            at<float>(pl, pf::kVelZ) = f->grim_vel[2];
            acc_y(pl) = 0.0f;
            if (f->timer1 > 0.0f) f->timer1 -= delta(pl);
            break;
        }
        fall_after_move(pl, vel_y(pl));   // past the grip
        play(pl, trick::kAirAir, 5, 3.0f);
        break;
    }
    }
    end_tick(pl, f);
}

void trick_up(void* pl) {   // action 39, SE moveAct_AirTrick_TrickUp 0x4D1380
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    switch (phase) {
    case 0:
        play(pl, trick::kUp, 4, 3.0f);
        clear_speed(pl);   // the move speed stays: SE moves him along the jump direction with it on the first rise tick
        set_jump_stat(pl, false);
        ++f->trick_up_count;
        restart_windows(f);
        ++phase;
        break;
    case 1: {
        // 0x50F's free0 (frame 9); SE has no motion-end fallback, ours ends the wait at the motion's end too (as Trick
        // Down / Forward do)
        if (!window_crossed(pl, f, kSeFree0) && !motion_end(pl)) break;
        // the rise, stopped under a ceiling: four rays 15 cm around him from 50 cm up to the rise + 130 cm of head room;
        // SE takes a hit's room only when it is below the previous hit's (not a running minimum)
        float range = trick::kUpRange, prev_hit = trick::kUpRange;
        const float* position = unit_pos(pl);
        static const float kRayOffsets[4][2] = {{15.0f, 0.0f}, {-15.0f, 0.0f}, {0.0f, 15.0f}, {0.0f, -15.0f}};
        for (const auto& ray_offset : kRayOffsets) {
            const float from[3] = {position[0] + ray_offset[0], position[1] + kUpRayStart, position[2] + ray_offset[1]};
            const float to[3] = {from[0], position[1] + kUpRayStart + trick::kUpRange + kUpHeadRoom, from[2]};
            float hit[3];
            if (!api->players->line_cast(from, to, 0, hit)) continue;
            float room = hit[1] - position[1] - kUpHeadRoom;
            if (room <= kUpMinRoom) room = kUpMinRoom;
            if (room < prev_hit) range = room;
            prev_hit = room;
        }
        f->trick_yaw = at<float>(pl, pf::kRotTarget);
        vel_y(pl) = range / trick::kUpFrame;
        acc_y(pl) = 0.0f;
        f->timer0 = trick::kUpFrame;
        at<uint8_t>(pl, pf::kJumpAtckCnt) = 0;   // initJumpBegin(JUMP_ATCK_AFTER_BEGIN)
        if (at<uint8_t>(pl, pf::kStickDir)) {
            f->trick_yaw = at<float>(pl, pf::kStickYaw);
            at<float>(pl, pf::kMoveVel) = trick::kUpStickMove;
        }
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        ++phase;
        break;
    }
    case 2: {
        api->players->calc_speed_xz(pl, at<float>(pl, pf::kJumpAng));
        f->timer0 -= delta(pl);
        if (f->timer0 > 0.0f) break;
        clear_speed(pl);
        // SE setActionFall(JUMP_TYPE_VERGIL_TRICK_UP, 0, 18, -0.1): DX9 has no type 9; its FALL (6) is the same path
        // (half the last tick's travel, capped at 14, along the direction he moved, no drag; -0.1 for one tick,
        // then the fall gravity), with SE's motion 4 / attr 1 / start 20 and without refilling the air hike and
        // wall jumps (SE's ATCK_AFTER_BEGIN only zeroes the air attack count)
        uint8_t* wall_jumps = &at<uint8_t>(pl, pf::kWJumpCnt);
        const uint8_t keep[3] = {wall_jumps[0], wall_jumps[1], wall_jumps[2]};
        const bool attacking = (at<uint32_t>(pl, pf::kActStat) & 4) != 0;
        api->players->set_action_fall(pl, kJumpNormal, 0.0f, trick::kUpAfterSpeedY, trick::kUpAfterGravity);
        play(pl, 4, 1, 0.0f, 20.0f);
        if (!attacking) std::memcpy(wall_jumps, keep, sizeof keep);
        at<uint8_t>(pl, pf::kJumpAtckCnt) = 0;
        break;
    }
    }
    end_tick(pl, f);
}

// the aerial Trick Down's horizontal speed (ours): the speed he had, fading, plus the backward drift
static void down_air_drift(void* pl, VergilFields* f) {
    const float keep = std::pow(trick::kDownACarryKeep, delta(pl));
    f->down_carry[0] *= keep;
    f->down_carry[1] *= keep;
    const float back = back_yaw(pl), speed = trick::kDownARange / trick::kDownAFrame;
    at<float>(pl, pf::kVelX) = f->down_carry[0] + std::sin(back) * speed;
    at<float>(pl, pf::kVelZ) = f->down_carry[1] + std::cos(back) * speed;
}

// Trick Down: a backward warp-step on the ground (41), a drop with a step back in the air (42). Ours in the air: no dead
// stop (his speed carries, fading, under a backward drift from the wind-up on: down_air_drift), and the step back
// carries into the landing as a slide (kDownASpeedMag)
void trick_down(void* pl, bool ground) {   // SE moveAct_AirTrick_TrickDownGround 0x4D1B00 / TrickDownAir 0x4D1CF0
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        if (ground) snap(pl);
        else set_jump_stat(pl, false);
        f->down_air_jdc = 0;
        f->down_carry[0] = ground ? 0.0f : at<float>(pl, pf::kVelX);
        f->down_carry[1] = ground ? 0.0f : at<float>(pl, pf::kVelZ);
        clear_speed(pl);
        if (!ground) down_air_drift(pl, f);
        set_atck_id(pl, 0);
        api->players->dodge_sensor(pl);   // a perfect dodge (dodge.cpp; SE makes it from an LMT event, bit 0x17)
        f->clear_on_action = 1;   // SE mSetActionClearSpeed: a cancel out of it starts at zero speed
        f->jump_buf = 0;
        play(pl, ground ? trick::kDownG : trick::kDownA, 5, 3.0f);
        restart_windows(f);
        ++phase;
        break;
    case 1: {
        if (ground) snap(pl);
        else down_air_drift(pl, f);   // ours: the wind-up drifts back (SE holds him still)
        if (!ground && melee_held(pl)) f->down_air_jdc = 1;   // a JDC charged in the air
        if (pressed(pl, kBtnJump)) f->jump_buf = 1;   // ours: a jump during the warp (C_JUMP can't buffer across the
                                                      // motion change to 0x506)
        if (!window_crossed(pl, f, kSeFree0) && !motion_end(pl)) break;   // free0: frame 5, the motion at 1.5x
        api->players->request_motion_attr(pl, 0, 1);
        if (ground) {
            at<float>(pl, pf::kMoveVel) = trick::kDownGRange / trick::kDownGFrame;
            f->timer0 = trick::kDownGFrame;
        } else {
            at<float>(pl, pf::kMoveVel) = trick::kDownARange / trick::kDownAFrame;
            vel_y(pl) = trick::kDownASpeedY;
            f->timer0 = trick::kDownAFrame + kDownAirDropExtra;
        }
        at<float>(pl, pf::kMoveAcc) = 0.0f;
        ++phase;
        break;
    }
    case 2: {
        if (pressed(pl, kBtnJump)) f->jump_buf = 1;
        bool to_land;
        if (ground) {
            snap(pl);
            api->players->move_ground(pl, back_yaw(pl));
            f->timer0 -= delta(pl);
            to_land = f->timer0 < 0.0f;
        } else {
            down_air_drift(pl, f);
            if (melee_held(pl)) f->down_air_jdc = 1;
            const bool on_ground = landed(pl);
            f->timer0 -= delta(pl);
            if (f->timer0 <= 0.0f) {   // SE: the fall keeps its speed (FALL: half of it along the way he moved)
                f->clear_on_action = 0;
                api->players->set_action_fall(pl, kJumpNormal, 20.0f, vel_y(pl), kFallGravityParam);
                break;
            }
            to_land = on_ground;
        }
        if (!to_land) break;
        play(pl, trick::kDownLand, 5, 3.0f);
        set_land_stat(pl, true);
        open_cancels(pl);
        ++phase;
        break;
    }
    case 3:
        if (f->jump_buf && at<int>(pl, pf::kMotCnclJump + 4) == 2) {   // C_JUMP open (mStat 2): press it
            at<uint8_t>(pl, pf::kMotCnclJump + 8) = 1;
            f->jump_buf = 0;
        }
        snap(pl);   // on the ground either way: the air drop has landed
        // the slide eases off a tick at a time (per tick as SE's, not scaled by the delta)
        at<float>(pl, pf::kMoveVel) *= ground ? trick::kDownGSpeedMag : trick::kDownASpeedMag;
        api->players->move_ground(pl, back_yaw(pl));
        if (motion_end(pl)) api->players->set_action_footwork(pl, 10.0f, 1);
        break;
    }
    end_tick(pl, f);
}

// Trick Side (action 40, SE moveAct_AirTrick_TrickSide 0x4D17B0): a short warp to the side, the heading curving round the
// target. Changes from SE (the user, 2026-12-04): on lock-on + left / right + trick instead of SE's DT side roll (the
// roll stays on jump), no Devil Trigger, the warp starts along the stick, and in the air too (ours: the warp holds his
// height, then the ground arrival (0x509 / 0x50A; the user, 2026-12-06: "use the ground anim for the side tricks"; the air
// trick's air arrival 0x502 before) with the slide easing off as on the ground and no gravity, as the air trick hangs, then
// the fall; until 2026-12-04 he dropped into the fall right after the warp).
void trick_side(void* pl) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    const bool right = f->trick_right != 0, air = f->trick_side_air != 0;
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0: {
        if (air) set_jump_stat(pl, false);
        else snap(pl);
        f->clear_on_action = air ? 0 : 1;
        clear_speed(pl);
        set_atck_id(pl, 0);
        api->players->dodge_sensor(pl);   // a perfect dodge (dodge.cpp)
        const float facing = at<float>(pl, pf::kRotNow);   // the lock-on stance faces the target
        face(pl, facing);
        const float side_turn = trick::kSideMoveRot * kDegToRad;
        f->trick_yaw = at<uint8_t>(pl, pf::kStickDir) ? at<float>(pl, pf::kStickYaw)
                                                       : rad_clamp(right ? facing - side_turn : facing + side_turn);
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        play(pl, right ? trick::kSideR : trick::kSideL, 5, 0.0f);
        ++phase;
        break;
    }
    case 1:   // SE waits for free0, which its events set from frame 0: the warp starts on the next tick
        if (!air) snap(pl);
        api->players->request_motion_attr(pl, 0, 1);
        at<float>(pl, pf::kMoveVel) = trick::kSideRange / trick::kSideFrame;
        at<float>(pl, pf::kMoveAcc) = 0.0f;
        f->timer0 = trick::kSideFrame;
        ++phase;
        break;
    case 2:
        f->trick_yaw = rad_clamp(f->trick_yaw + (right ? kSideWarpTurn : -kSideWarpTurn));
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        trick_move(pl, air, f->trick_yaw);
        f->timer0 -= delta(pl);
        if (f->timer0 >= 0.0f) break;
        open_cancels(pl);
        if (!air) set_land_stat(pl, true);
        play(pl, right ? trick::kSideEndR : trick::kSideEndL, 5, 0.0f);
        restart_windows(f);
        ++phase;
        break;
    case 3: {
        float yaw;
        if (held_lockon_yaw(pl, &yaw)) rotate_request(pl, yaw, trick::kTurnLockOn);   // every tick: read only
        at<float>(pl, pf::kMoveVel) *= trick::kSideSpeedMag;   // per tick as SE's, not scaled by the delta
        const SeWindow* free0 = window_crossed(pl, f, kSeFree0);
        if (!air && free0 && free0->work == 10) at<float>(pl, pf::kMoveVel) = 0.0f;   // SE stops the slide (0x509 / 0x50A frames 26-29)
        f->trick_yaw = rad_clamp(f->trick_yaw + (right ? -kSideSlideTurn : kSideSlideTurn));
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        trick_move(pl, air, f->trick_yaw);
        if (air) {
            // the fall from the ground arrival's frame 10, where its windows open (the user, 2026-12-06: "transition into
            // fall sooner to avoid the awkward grounded pose": the rest of 0x509 / 0x50A settles into the ground stance)
            if (frame(pl) >= trick::kSideAirFall || motion_end(pl)) footwork_or_fall(pl, 10.0f);   // as the air trick's end
            break;
        }
        if (motion_end(pl)) api->players->set_action_footwork(pl, 10.0f, 1);
        break;
    }
    }
    end_tick(pl, f);
}

// The stick's side relative to his facing: 1 = left, -1 = right, 0 = not sideways (45-135 degrees off). Game yaw turns
// from +z toward +x, and +x is his left when he faces +z. Kept relative to his facing on purpose (the user, 2026-12-05:
// it lets a move that turned him round reverse a trick, e.g. a ground Trick Down that goes forward)
int stick_side(void* pl) {
    if (!at<uint8_t>(pl, pf::kStickDir)) return 0;   // stick at rest
    const float off_facing = rad_clamp(at<float>(pl, pf::kStickYaw) - at<float>(pl, pf::kRotNow));
    const float angle = std::fabs(off_facing);
    if (angle < 0.785398f || angle > 2.356194f) return 0;
    return off_facing > 0.0f ? 1 : -1;
}

// Trick Forward (action 47, ours: the user 2026-12-05, "a back+forward trick that teleports him a short distance
// forward"): lock-on + back then forward (15 frames each, Heavy Rain's command) + style. The air trick's warp-out
// (0x500) to its free0, a 300 cm warp toward the lock-on target over 3 frames (its direction only: a fixed distance,
// through enemies, without the body push as the air trick's warp), then the air trick's arrival (0x501 on the ground,
// 0x502 in the air: its windows) with a short slide; in the air he holds his height through the arrival, then falls
void trick_forward(void* pl) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    const bool air = f->trick_fwd_air != 0;
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0: {
        if (air) set_jump_stat(pl, false);
        else snap(pl);
        f->clear_on_action = air ? 0 : 1;
        clear_speed(pl);
        float yaw = at<float>(pl, pf::kRotNow);
        lockon_yaw(pl, &yaw);   // the move's start
        face(pl, yaw);
        f->trick_yaw = yaw;
        at<float>(pl, pf::kJumpAng) = yaw;
        play(pl, trick::kAirStart, 4, 3.0f);
        restart_windows(f);
        ++phase;
        break;
    }
    case 1:
        if (air) {   // his height held
            vel_y(pl) = 0.0f;
            acc_y(pl) = 0.0f;
        } else {
            snap(pl);
        }
        if (!window_crossed(pl, f, kSeFree0) && !motion_end(pl)) break;   // the warp-out's free0 (frame 4)
        api->players->request_motion_attr(pl, 0, 1);
        body_weight(pl, kWeightNone);   // no body push: he goes through enemies
        at<float>(pl, pf::kMoveVel) = trick::kFwdRange / trick::kFwdFrame;
        at<float>(pl, pf::kMoveAcc) = 0.0f;
        f->timer0 = trick::kFwdFrame;
        ++phase;
        break;
    case 2:
        trick_move(pl, air, f->trick_yaw);
        f->timer0 -= delta(pl);
        if (f->timer0 >= 0.0f) break;
        body_weight(pl, kWeightMiddle0);   // WT_MIDDLE0 again (an action change restores it too)
        open_cancels(pl);
        play(pl, air ? trick::kAirAir : trick::kAirLand, air ? 4 : 5, 3.0f);
        if (!air) set_land_stat(pl, true);
        restart_windows(f);
        ++phase;
        break;
    case 3:
        at<float>(pl, pf::kMoveVel) *= trick::kFwdSpeedMag;   // per tick, not scaled by the delta
        trick_move(pl, air, f->trick_yaw);
        if (motion_end(pl)) {
            if (air) footwork_or_fall(pl, 10.0f);
            else api->players->set_action_footwork(pl, 10.0f, 1);
        }
        break;
    }
    end_tick(pl, f);
}
