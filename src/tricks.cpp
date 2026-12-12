// tricks.cpp: the tricks (V3 M3; SE uPlayerVergil::moveAct_AirTrick_*).
#include "vergil.hpp"

// every tick (slots.cpp move_player_before): the lock-on target's trailing position, reset when the target changes
void trick_lag_update(void* pl, VergilFields* f) {
    float t[3];
    // the held target, read only (API 19): lockon_target asks the game's getLockOnTarget(1, ...), which picks a target
    // as a side effect; every tick without lock-on it broke Trick Up (2026-12-06), with lock-on held the target switch
    // while moving (the user, 2026-12-12: "you can't switch locked on enemy while moving")
    void* target = !(at<uint32_t>(pl, pf::kBtnOn) & 0x10) ? nullptr
                 : api->version >= 19 ? api->players->lockon_current(pl, t) : api->players->lockon_target(pl, t);
    if (!target || target != f->lag_target) {
        f->lag_target = target;
        if (target) std::memcpy(f->lag_point, t, 12);
        return;
    }
    const float k = 1.0f - std::pow(trick::kLagKeep, delta(pl));
    for (int i = 0; i < 3; ++i) f->lag_point[i] += (t[i] - f->lag_point[i]) * k;
}

// the trick's aim: SE's is the target's lock-on point every tick; ours trails it (trick_lag_update)
static bool lagged_point(void* pl, VergilFields* f, void* target, float out[3]) {
    if (!target || f->lag_target != target) return false;
    std::memcpy(out, f->lag_point, 12);
    return true;
}

void trick_point(void* pl, VergilFields* f, bool first, float out[3]) {
    float t[3];
    if (api->players->lockon_target(pl, t) == f->trick_target && f->trick_target)
        if (!lagged_point(pl, f, f->trick_target, f->trick_point)) std::memcpy(f->trick_point, t, 12);
    const float* p = &at<float>(pl, pf::kPos);
    const float* tp = f->trick_point;
    const float dx = tp[0] - p[0], dy = tp[1] - p[1], dz = tp[2] - p[2];
    const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    const float nx = len > 1e-4f ? dx / len : 0.0f, nz = len > 1e-4f ? dz / len : 0.0f;
    const float bx = tp[0] - nx * 100.0f, bz = tp[2] - nz * 100.0f;
    if (first) {
        const float ox = p[0] - bx, oz = p[2] - bz, ol = std::sqrt(ox * ox + oz * oz);
        const float k = (ol > 1e-4f ? 1.0f / ol : 0.0f) * trick::kOffsetZAir;
        f->trick_offset[0] = ox * k;
        f->trick_offset[2] = oz * k;
    }
    out[0] = bx + f->trick_offset[0];
    out[1] = tp[1] + trick::kOffsetY;
    out[2] = bz + f->trick_offset[2];
}

// the tricks' state functions, SE's physics (Vibed/Vergil/se_physics.md "tricks", numbers from the SE IDB)
void air_trick(void* pl) {   // action 36, SE moveAct_AirTrick_Normal 0x4D2530
    VergilFields* f = fields_of(pl);
    int& phase = at<int>(pl, pf::kPhase);
    se_speed(pl, f);
    float pt[3];
    switch (phase) {
    case 0: {
        api->players->set_motion(pl, trick::kAirStart, 4, 3.0f, 0.0f, 1.0f);
        set_atck_id(pl, 0);
        f->trick_target = api->players->lockon_target(pl, f->trick_point);
        if (!f->trick_target) { api->players->set_action_footwork(pl, 10.0f, 1); return; }
        lagged_point(pl, f, f->trick_target, f->trick_point);
        trick_point(pl, f, true, pt);
        f->trick_yaw = api->players->target_angle(pl, f->trick_point);
        rotate_request(pl, f->trick_yaw, trick::kTurnStart);
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        clear_speed(pl);
        set_jump_stat(pl, false);
        init_jump_begin(pl, 0);   // SE initJumpBegin(JUMP_NORM_BEGIN): a new air time, wall jumps / hikes refilled
        f->timer0 = trick::kWarpFrame;
        f->timer1 = trick::kLimitFrame;
        f->cut_prev_frame = 0.0f;
        ++phase;
        return;
    }
    case 1: {
        f->timer0 -= delta(pl);
        const int free0 = se_free0(pl, f);
        f->cut_prev_frame = frame(pl);
        if (!free0 && f->timer0 > 0.0f) return;
        set_jump_stat(pl, false);
        trick_point(pl, f, false, pt);
        const float* p = &at<float>(pl, pf::kPos);
        // checkSetGround: a target he stands level with (the point, 150 cm below its lock-on point, within 200 cm)
        f->trick_ground = at<float>(pl, pf::kVelY) <= 0.0f && api->players->is_land(pl) && std::fabs(pt[1] - p[1]) < trick::kGroundY;
        at<uint32_t>(pl, pf::kYoyaku) = 0;
        const float dx = pt[0] - p[0], dz = pt[2] - p[2];
        at<float>(pl, pf::kMoveVel) = std::sqrt(dx * dx + dz * dz) / trick::kWarpFrame;
        at<float>(pl, pf::kMoveAcc) = 0.0f;
        if (f->trick_ground) at<uint32_t>(pl, pf::kActLimit) |= 1;
        else at<float>(pl, pf::kVelY) = (pt[1] - p[1]) / trick::kWarpFrame;
        f->timer0 = trick::kWarpFrame;
        api->players->request_motion_attr(pl, 0, 1);
        body_weight(pl, -1);   // SE: no body push for the warp (passes through enemies)
        ++phase;
        return;
    }
    case 2: {
        body_weight(pl, -1);
        trick_point(pl, f, false, pt);
        const float* p = &at<float>(pl, pf::kPos);
        const float dx = pt[0] - p[0], dy = pt[1] - p[1], dz = pt[2] - p[2];
        const float rest = std::sqrt(dx * dx + dz * dz);
        if (at<float>(pl, pf::kMoveVel) > rest) at<float>(pl, pf::kMoveVel) = rest;   // no overshoot
        float& vy = at<float>(pl, pf::kVelY);
        if ((vy > 0.0f && vy > dy) || (vy < 0.0f && std::fabs(vy) > std::fabs(dy))) vy = dy;
        api->players->calc_speed_xz(pl, api->players->target_angle(pl, pt));
        f->timer0 -= delta(pl);
        if (f->timer0 >= 0.0f) return;   // SE ends when the timer is below 0: 6 moving ticks for WarpFrame 5
        body_weight(pl, 5);
        clear_speed(pl);
        at<float>(pl, pf::kMoveVel) = 0.0f;
        f->trick_wait = trick::kNextWait;
        const bool landed = at<float>(pl, pf::kVelY) <= 0.0f && api->players->is_land(pl);
        if (landed) set_land_stat(pl, true);
        api->players->set_motion(pl, landed ? trick::kAirLand : trick::kAirAir, 4, 3.0f, 0.0f, 1.0f);
        float yaw;
        if (lockon_yaw(pl, &yaw)) rotate_request(pl, yaw, trick::kTurnLockOn);
        open_cancels(pl);
        ++phase;
        return;
    }
    case 3:
        clear_speed(pl);   // he hangs (no gravity) until the motion ends
        if (!motion_end(pl)) return;
        if (api->players->is_land(pl)) api->players->set_action_footwork(pl, 10.0f, 1);
        else api->players->set_action_fall(pl, 8, 20.0f, 0.0f, 1000000.0f);
        return;
    }
}

void trick_up(void* pl) {   // action 39, SE moveAct_AirTrick_TrickUp 0x4D1380
    VergilFields* f = fields_of(pl);
    int& phase = at<int>(pl, pf::kPhase);
    switch (phase) {
    case 0:
        api->players->set_motion(pl, trick::kUp, 4, 3.0f, 0.0f, 1.0f);
        clear_speed(pl);   // the move speed stays: SE moves him along the jump direction with it on the first rise tick
        set_jump_stat(pl, false);
        if (f) ++f->trick_up_count;
        f->cut_prev_frame = 0.0f;
        ++phase;
        return;
    case 1: {
        const int free0 = se_free0(pl, f);   // 0x50F frame 9; SE has no motion-end fallback
        f->cut_prev_frame = frame(pl);
        if (!free0) return;
        // the rise, stopped under a ceiling: four rays 15 cm around him from 50 cm up to the rise + 130 cm of head room;
        // SE takes a hit's room only when it is below the previous hit's (not a running minimum)
        float range = trick::kUpRange, prev_hit = trick::kUpRange;
        const float* p = &at<float>(pl, pf::kPos);
        static const float kOfs[4][2] = {{15.0f, 0.0f}, {-15.0f, 0.0f}, {0.0f, 15.0f}, {0.0f, -15.0f}};
        for (int i = 0; i < 4; ++i) {
            const float from[3] = {p[0] + kOfs[i][0], p[1] + 50.0f, p[2] + kOfs[i][1]};
            const float to[3] = {from[0], p[1] + 50.0f + trick::kUpRange + 130.0f, from[2]};
            float hit[3];
            if (!api->players->line_cast(from, to, 0, hit)) continue;
            float room = hit[1] - p[1] - 130.0f;
            if (room <= 10.0f) room = 10.0f;
            if (room < prev_hit) range = room;
            prev_hit = room;
        }
        f->trick_yaw = at<float>(pl, pf::kRotTarget);
        at<float>(pl, pf::kVelY) = range / trick::kUpFrame;
        at<float>(pl, pf::kAccY) = 0.0f;
        f->timer0 = trick::kUpFrame;
        at<uint8_t>(pl, pf2::kJumpAtckCnt) = 0;   // initJumpBegin(JUMP_ATCK_AFTER_BEGIN)
        if (at<uint8_t>(pl, pf::kStickDir)) {
            f->trick_yaw = at<float>(pl, pf::kStickYaw);
            at<float>(pl, pf::kMoveVel) = trick::kUpStickMove;
        }
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        ++phase;
        return;
    }
    case 2:
        api->players->calc_speed_xz(pl, at<float>(pl, pf::kJumpAng));
        f->timer0 -= delta(pl);
        if (f->timer0 > 0.0f) return;
        clear_speed(pl);
        {
            // SE setActionFall(JUMP_TYPE_VERGIL_TRICK_UP, 0, 18, -0.1): DX9 has no type 9; its FALL (6) is the same path
            // (half the last tick's travel, capped at 14, along the direction he moved, no drag; -0.1 for one tick,
            // then the fall gravity), with SE's motion 4 / attr 1 / start 20 and without refilling the air hike and
            // wall jumps (SE's ATCK_AFTER_BEGIN only zeroes the air attack count)
            uint8_t* walls = &at<uint8_t>(pl, pf2::kWJumpCnt);
            const uint8_t keep[3] = {walls[0], walls[1], walls[2]};
            const bool attacking = (at<uint32_t>(pl, pf2::kActStat) & 4) != 0;
            api->players->set_action_fall(pl, 6, 0.0f, trick::kUpAfterSpeedY, trick::kUpAfterGravity);
            api->players->set_motion(pl, 4, 1, 0.0f, 20.0f, 1.0f);
            if (!attacking) std::memcpy(walls, keep, 3);
            at<uint8_t>(pl, pf2::kJumpAtckCnt) = 0;
        }
        return;
    }
}

// the aerial Trick Down's horizontal speed (ours): the speed he had, fading, plus the backward drift
static void down_air_drift(void* pl, VergilFields* f) {
    const float keep = std::pow(trick::kDownACarryKeep, delta(pl));
    f->down_carry[0] *= keep;
    f->down_carry[1] *= keep;
    const float by = back_yaw(pl), v = trick::kDownARange / trick::kDownAFrame;
    at<float>(pl, 0xEC0) = f->down_carry[0] + std::sin(by) * v;
    at<float>(pl, 0xEC8) = f->down_carry[1] + std::cos(by) * v;
}

// Trick Down: a backward warp-step on the ground (41), a drop with a step back in the air (42). Ours in the air: no dead
// stop (his speed carries, fading, under a backward drift from the wind-up on: down_air_drift), and the step back
// carries into the landing as a slide (kDownASpeedMag)
void trick_down(void* pl, bool ground) {   // SE moveAct_AirTrick_TrickDownGround 0x4D1B00 / TrickDownAir 0x4D1CF0
    VergilFields* f = fields_of(pl);
    int& phase = at<int>(pl, pf::kPhase);
    se_speed(pl, f);
    switch (phase) {
    case 0:
        if (ground) snap(pl);
        else set_jump_stat(pl, false);
        f->down_air_jdc = 0;
        f->down_carry[0] = ground ? 0.0f : at<float>(pl, 0xEC0);
        f->down_carry[1] = ground ? 0.0f : at<float>(pl, 0xEC8);
        clear_speed(pl);
        if (!ground) down_air_drift(pl, f);
        set_atck_id(pl, 0);
        f->clear_on_action = 1;   // SE mSetActionClearSpeed: a cancel out of it starts at zero speed
        f->jump_buf = 0;
        api->players->set_motion(pl, ground ? trick::kDownG : trick::kDownA, 5, 3.0f, 0.0f, 1.0f);
        f->cut_prev_frame = 0.0f;
        ++phase;
        return;
    case 1: {
        if (ground) snap(pl);
        else down_air_drift(pl, f);   // ours: the wind-up drifts back (SE holds him still)
        if (!ground && (at<uint32_t>(pl, pf::kBtnOn) & 1)) f->down_air_jdc = 1;   // a JDC charged in the air
        if (at<uint32_t>(pl, pf::kBtnTrg) & 0x4) f->jump_buf = 1;   // ours: a jump during the warp (C_JUMP can't buffer
                                                                   // across the motion change to 0x506)
        const int free0 = se_free0(pl, f);   // frame 5, the motion at 1.5x
        f->cut_prev_frame = frame(pl);
        if (!free0 && !motion_end(pl)) return;
        api->players->request_motion_attr(pl, 0, 1);
        if (ground) {
            at<float>(pl, pf::kMoveVel) = trick::kDownGRange / trick::kDownGFrame;
            f->timer0 = trick::kDownGFrame;
        } else {
            at<float>(pl, pf::kMoveVel) = trick::kDownARange / trick::kDownAFrame;
            at<float>(pl, pf::kVelY) = trick::kDownASpeedY;
            f->timer0 = trick::kDownAFrame + 30.0f;
        }
        at<float>(pl, pf::kMoveAcc) = 0.0f;
        ++phase;
        return;
    }
    case 2: {
        if (at<uint32_t>(pl, pf::kBtnTrg) & 0x4) f->jump_buf = 1;
        bool to_land;
        if (ground) {
            snap(pl);
            api->players->move_ground(pl, back_yaw(pl));
            f->timer0 -= delta(pl);
            to_land = f->timer0 < 0.0f;
        } else {
            down_air_drift(pl, f);
            if (at<uint32_t>(pl, pf::kBtnOn) & 1) f->down_air_jdc = 1;
            const bool landed = at<float>(pl, pf::kVelY) <= 0.0f && api->players->is_land(pl);
            f->timer0 -= delta(pl);
            if (f->timer0 <= 0.0f) {   // SE: the fall keeps its speed (FALL: half of it along the way he moved)
                f->clear_on_action = 0;
                api->players->set_action_fall(pl, 6, 20.0f, at<float>(pl, pf::kVelY), 1000000.0f);
                return;
            }
            to_land = landed;
        }
        if (!to_land) return;
        api->players->set_motion(pl, trick::kDownLand, 5, 3.0f, 0.0f, 1.0f);
        set_land_stat(pl, true);
        open_cancels(pl);
        ++phase;
        return;
    }
    case 3:
        if (f->jump_buf && at<int>(pl, 0x3174) == 2) {   // C_JUMP open (cMotCancel[4] +0x3170, mStat +4): press it
            at<uint8_t>(pl, 0x3178) = 1;
            f->jump_buf = 0;
        }
        snap(pl);   // on the ground either way: the air drop has landed
        at<float>(pl, pf::kMoveVel) *= ground ? trick::kDownGSpeedMag : trick::kDownASpeedMag;
        api->players->move_ground(pl, back_yaw(pl));
        if (motion_end(pl)) api->players->set_action_footwork(pl, 10.0f, 1);
        return;
    }
}

// Trick Side (action 40, SE moveAct_AirTrick_TrickSide 0x4D17B0): a short warp to the side, the heading curving round the
// target. Changes from SE (the user, 2026-12-04): on lock-on + left / right + trick instead of SE's DT side roll (the
// roll stays on jump), no Devil Trigger, the warp starts along the stick, and in the air too (ours: the warp holds his
// height, then the ground arrival (0x509 / 0x50A; the user, 2026-12-06: "use the ground anim for the side tricks"; the air
// trick's air arrival 0x502 before) with the slide easing off as on the ground and no gravity, as the air trick hangs, then
// the fall; until 2026-12-04 he dropped into the fall right after the warp).
void trick_side(void* pl) {
    VergilFields* f = fields_of(pl);
    int& phase = at<int>(pl, pf::kPhase);
    const bool right = f->trick_right != 0, air = f->trick_side_air != 0;
    se_speed(pl, f);
    switch (phase) {
    case 0: {
        if (air) set_jump_stat(pl, false);
        else snap(pl);
        f->clear_on_action = air ? 0 : 1;
        clear_speed(pl);
        set_atck_id(pl, 0);
        const float ang = at<float>(pl, pf::kRotNow);   // the lock-on stance faces the target
        face(pl, ang);
        const float rot = trick::kSideMoveRot * 0.0174532925f;
        f->trick_yaw = at<uint8_t>(pl, pf::kStickDir) ? at<float>(pl, pf::kStickYaw)
                                                       : rad_clamp(right ? ang - rot : ang + rot);
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        api->players->set_motion(pl, right ? trick::kSideR : trick::kSideL, 5, 0.0f, 0.0f, 1.0f);
        ++phase;
        return;
    }
    case 1:   // SE waits for free0, which its events set from frame 0: the warp starts on the next tick
        if (!air) snap(pl);
        api->players->request_motion_attr(pl, 0, 1);
        at<float>(pl, pf::kMoveVel) = trick::kSideRange / trick::kSideFrame;
        at<float>(pl, pf::kMoveAcc) = 0.0f;
        f->timer0 = trick::kSideFrame;
        ++phase;
        return;
    case 2:
        f->trick_yaw = rad_clamp(f->trick_yaw + (right ? 0.052359879f : -0.052359879f));
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        if (air) {
            api->players->calc_speed_xz(pl, f->trick_yaw);
            at<float>(pl, pf::kVelY) = 0.0f;
            at<float>(pl, pf::kAccY) = 0.0f;
        } else {
            snap(pl);
            api->players->move_ground(pl, f->trick_yaw);
        }
        f->timer0 -= delta(pl);
        if (f->timer0 >= 0.0f) return;
        open_cancels(pl);
        if (!air) set_land_stat(pl, true);
        api->players->set_motion(pl, right ? trick::kSideEndR : trick::kSideEndL, 5, 0.0f, 0.0f, 1.0f);
        f->cut_prev_frame = 0.0f;
        ++phase;
        return;
    case 3: {
        float yaw;
        if (lockon_yaw(pl, &yaw)) rotate_request(pl, yaw, trick::kTurnLockOn);
        at<float>(pl, pf::kMoveVel) *= trick::kSideSpeedMag;
        if (!air && se_free0(pl, f) == 10) at<float>(pl, pf::kMoveVel) = 0.0f;   // SE stops the slide (0x509 / 0x50A frames 26-29)
        f->cut_prev_frame = frame(pl);
        f->trick_yaw = rad_clamp(f->trick_yaw + (right ? -0.017453292f : 0.017453292f));
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        if (air) {
            api->players->calc_speed_xz(pl, f->trick_yaw);
            at<float>(pl, pf::kVelY) = 0.0f;
            at<float>(pl, pf::kAccY) = 0.0f;
            // the fall from the ground arrival's frame 10, where its windows open (the user, 2026-12-06: "transition into
            // fall sooner to avoid the awkward grounded pose": the rest of 0x509 / 0x50A settles into the ground stance)
            if (frame(pl) < trick::kSideAirFall && !motion_end(pl)) return;
            if (api->players->is_land(pl)) api->players->set_action_footwork(pl, 10.0f, 1);
            else api->players->set_action_fall(pl, 8, 20.0f, 0.0f, 1000000.0f);   // as the air trick's end
            return;
        }
        snap(pl);
        api->players->move_ground(pl, f->trick_yaw);
        if (motion_end(pl)) api->players->set_action_footwork(pl, 10.0f, 1);
        return;
    }
    }
}

// The stick's side relative to his facing: 1 = left, -1 = right, 0 = not sideways (45-135 degrees off). Game yaw turns
// from +z toward +x, and +x is his left when he faces +z. Kept relative to his facing on purpose (the user, 2026-12-05:
// it lets a move that turned him round reverse a trick, e.g. a ground Trick Down that goes forward)
int stick_side(void* pl) {
    if (!at<uint8_t>(pl, pf::kStickDir)) return 0;   // stick at rest
    const float d = rad_clamp(at<float>(pl, pf::kStickYaw) - at<float>(pl, pf::kRotNow));
    const float a = std::fabs(d);
    if (a < 0.785398f || a > 2.356194f) return 0;
    return d > 0.0f ? 1 : -1;
}

// Trick Forward (action 47, ours: the user 2026-12-05, "a back+forward trick that teleports him a short distance
// forward"): lock-on + back then forward (15 frames each, Heavy Rain's command) + style. The air trick's warp-out
// (0x500) to its free0, a 300 cm warp toward the lock-on target over 3 frames (its direction only: a fixed distance,
// through enemies, without the body push as the air trick's warp), then the air trick's arrival (0x501 on the ground,
// 0x502 in the air: its windows) with a short slide; in the air he holds his height through the arrival, then falls
void trick_forward(void* pl) {
    VergilFields* f = fields_of(pl);
    int& phase = at<int>(pl, pf::kPhase);
    const bool air = f->trick_fwd_air != 0;
    se_speed(pl, f);
    auto hold = [pl, air]() {
        if (air) { at<float>(pl, pf::kVelY) = 0.0f; at<float>(pl, pf::kAccY) = 0.0f; }
        else snap(pl);
    };
    switch (phase) {
    case 0: {
        if (air) set_jump_stat(pl, false);
        else snap(pl);
        f->clear_on_action = air ? 0 : 1;
        clear_speed(pl);
        float yaw = at<float>(pl, pf::kRotNow);
        lockon_yaw(pl, &yaw);
        face(pl, yaw);
        f->trick_yaw = yaw;
        at<float>(pl, pf::kJumpAng) = yaw;
        api->players->set_motion(pl, trick::kAirStart, 4, 3.0f, 0.0f, 1.0f);
        f->cut_prev_frame = 0.0f;
        ++phase;
        return;
    }
    case 1: {
        hold();
        const int free0 = se_free0(pl, f);   // the warp-out's free0 (frame 4)
        f->cut_prev_frame = frame(pl);
        if (!free0 && !motion_end(pl)) return;
        api->players->request_motion_attr(pl, 0, 1);
        body_weight(pl, -1);   // no body push: he goes through enemies
        at<float>(pl, pf::kMoveVel) = trick::kFwdRange / trick::kFwdFrame;
        at<float>(pl, pf::kMoveAcc) = 0.0f;
        f->timer0 = trick::kFwdFrame;
        ++phase;
        return;
    }
    case 2:
        if (air) {
            api->players->calc_speed_xz(pl, f->trick_yaw);
            hold();
        } else {
            snap(pl);
            api->players->move_ground(pl, f->trick_yaw);
        }
        f->timer0 -= delta(pl);
        if (f->timer0 >= 0.0f) return;
        body_weight(pl, 5);    // WT_MIDDLE0 again (an action change restores it too)
        open_cancels(pl);
        api->players->set_motion(pl, air ? trick::kAirAir : trick::kAirLand, air ? 4 : 5, 3.0f, 0.0f, 1.0f);
        if (!air) set_land_stat(pl, true);
        f->cut_prev_frame = 0.0f;
        ++phase;
        return;
    case 3:
        at<float>(pl, pf::kMoveVel) *= trick::kFwdSpeedMag;
        if (air) {
            api->players->calc_speed_xz(pl, f->trick_yaw);
            hold();
            if (!motion_end(pl)) return;
            if (api->players->is_land(pl)) api->players->set_action_footwork(pl, 10.0f, 1);
            else api->players->set_action_fall(pl, 8, 20.0f, 0.0f, 1000000.0f);
            return;
        }
        snap(pl);
        api->players->move_ground(pl, f->trick_yaw);
        if (motion_end(pl)) api->players->set_action_footwork(pl, 10.0f, 1);
        return;
    }
}
