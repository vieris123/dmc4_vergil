// roundtrip.cpp: Force Edge's Round Trip (V5.2; SE moveAtck_FE_RoundTrip 0x4D9B50 / _RoundTripAir 0x4D9C20, the thrown
// sword uPlWpVergilForceEdge::setThrow 0x523A90 / update 0x524380 / setReturn 0x524070, uPlayerVergil::updateRoundTrip
// 0x4F7D50; the brief in Vibed/Vergil/v5_weapons.md "V5.2 part 2").
// Press melee with Force Edge held, hold 105 ticks (kHold: SE's 60 + 0.75 s, the user's), release (command 30): he throws
// the sword to a fixed point ahead (8 m, 1 m up; in the air 2.4 m ahead, 30 cm down) at 50 cm a tick. It stops at walls
// and hovers there spinning, hitting (pl030Shl group 11 / atk 19 every 8 ticks at Concentration 2) and pulling (group 14
// / atk 31, a 5 m sphere, every 22), until 240 ticks pass or melee is pressed with Force Edge selected; then it flies back
// to him at 60 cm a tick (turning 30 degrees a tick, half speed while it turns) and is caught. RT Return (65 / 66,
// MoveDef files) starts from the same press (etc 12 = the sword is out). Ours (the user, 2026-12-05): with a lock-on
// target it homes on it and stays on it (SE has that code but never reaches it), and the return keeps cutting (SE's
// clears the hits).
// The charge effects and sounds on the held sword are round_trip_charge_fx_update below. Not ported: the damage decay per
// re-arm (x0.9).
#include "vergil.hpp"

#include <cmath>

namespace {

constexpr float kFrame = 240.0f;                    // RoundTrip_Frame (every Concentration level)
constexpr float kSpeed = 50.0f, kReturnSpeed = 60.0f, kSpin = 0.6f;   // RoundTrip_Speed / ReturnSpeed / AddRot
constexpr float kColFrame = 8.0f, kPullFrame = 22.0f;                 // RoundTrip_ColFrame[2], RoundTrip_PullColFrame
constexpr int kCol = 11, kAtk = 19, kPullCol = 14, kPullAtk = 31;      // pl030Shl
constexpr float kReturnFailsafe = 600.0f;           // ticks of coming back before it's taken away wherever it is
// ours: the sword's own limit while out, past the owner's recall at kFrame (round_trip_update); for an owner that stops
// ticking (put away, removed): the margin is generous, so the owner's clock (slowed by hit stop) always recalls it first
constexpr float kOwnerMargin = 120.0f;
constexpr float kCenterHeight = 100.0f;             // getCenterPos: about 100 cm above his feet
constexpr float kMaxTurn = 0.5236f;                 // moveTarget's 30 degrees a tick
constexpr uint32_t kWallCastFilter = 0x40400;       // line_cast's filter for the walls that stop the throw
constexpr int kFxSword = 0x4E, kFxStay = 0x62;      // ec130_22v3 on the sword, ec130_22v5 where it is

// rows (SE atckDefTbl, verbatim): command 30 (melee held, released), Force Edge (0xC), etc 13 (the sword isn't thrown)
const uint32_t kRtRows[2][14] = {
    {2, fe::kIdRoundTrip, 3, 1, 0x1E, 0xC, 0xFFFFFFFF, 0xD, 1, 0x03000001, 0, 0, 0, 0},
    {2, fe::kIdRoundTripAir, 3, 1, 0x1E, 0xC, 0xFFFFFFFF, 0xD, 2, 0x03000001, 0, 0, 0, 0},
};

int g_rt_cls = -1;

struct RtFields {
    float target[3];    // the point ahead it flies to (mRoundPos, world)
    float vel[3];       // the return's direction and step (mVel)
    float spin;         // radians turned so far
    float yaw;          // the throw's facing
    float col_timer, pull_timer, ret_timer;
    uint8_t state;      // 0 out / hovering, 1 homing on the target, 2 on the target, 3 coming back
    uint8_t pad[3];
    void* unit;         // the lock-on target it homes on (ours, the user 2026-12-05; SE's homing is dead code)
    float ofs[3];       // its lock-on point against its position, at the throw
    float spin_sound_timer;   // ticks to the next spin whoosh (SE mSeTimer: 0 at setThrow, so the first plays at once)
    float age;          // ours: ticks since the throw (the failsafe recall, kFrame + kOwnerMargin)
};

// the spinning sword's whoosh (style bank, at the sword's place): SE uPlWpVergilForceEdge::update 0x524380 plays it while
// mIsRoundTrip each time mSeTimer runs out, then sets it to 6
constexpr int kSoundSpin = 0x6D;
constexpr float kSpinSoundFrames = 6.0f;

// the target's lock-on point now: its position plus the offset seen at the throw; false = gone or dead
bool target_point(RtFields* sword, float* out) {
    if (!sword->unit || !alive_enemy(sword->unit)) return false;
    const float* target_pos = unit_pos(sword->unit);
    for (int axis = 0; axis < 3; ++axis) out[axis] = target_pos[axis] + sword->ofs[axis];
    return true;
}

// a re-arm of the blade's hit (a new group: what it hit can be hit again)
void rearm(dmc4_shell shell, RtFields* sword, float dt) {
    sword->col_timer += dt;
    if (sword->col_timer >= kColFrame) {
        sword->col_timer -= kColFrame;
        api->shells->set_collision(shell, kCol, kAtk, 5.0f, 1);
    }
}

bool rt_ok() { return api->shells && g_rt_cls >= 0; }

void set_spin(dmc4_shell shell, float yaw) {
    const float rotation[4] = {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
    api->shells->set_rot(shell, rotation);
}

// moveTarget(pos, speed, type 1) 0x5233C0: straight on when within ~25.8 degrees, else turn 30 degrees a tick about y at
// half speed. true = arrived
bool move_to(dmc4_shell shell, RtFields* sword, const float* goal, float speed, float dt) {
    float position[3];
    if (!api->shells->get_pos(shell, position)) return false;
    const float step = (speed > 0.0f ? speed : 0.5f) * dt;
    float to_goal[3] = {goal[0] - position[0], goal[1] - position[1], goal[2] - position[2]};
    const float distance = length3(to_goal);
    if (distance <= step) {
        api->shells->set_pos(shell, goal);
        return true;
    }
    for (float& component : to_goal) component /= distance;
    const float heading_length = length3(sword->vel);
    float heading[3] = {to_goal[0], to_goal[1], to_goal[2]};
    if (heading_length > 0.0f) for (int axis = 0; axis < 3; ++axis) heading[axis] = sword->vel[axis] / heading_length;
    float move[3];
    if (to_goal[0] * heading[0] + to_goal[1] * heading[1] + to_goal[2] * heading[2] >= 0.9f) {
        for (int axis = 0; axis < 3; ++axis) move[axis] = to_goal[axis] * step;
    } else {
        float turn_needed = std::atan2(to_goal[0], to_goal[2]) - std::atan2(heading[0], heading[2]);
        while (turn_needed < 0.0f) turn_needed += 6.2831853f;
        while (turn_needed >= 6.2831853f) turn_needed -= 6.2831853f;
        const float max_turn = dt * kMaxTurn;
        float direction[3];
        if (max_turn > turn_needed || max_turn > 6.2831853f - turn_needed) {
            direction[0] = to_goal[0]; direction[1] = to_goal[1]; direction[2] = to_goal[2];
        } else {
            const float turn = turn_needed >= 3.14159265f ? -max_turn : max_turn;
            const float cosine = std::cos(turn), sine = std::sin(turn);
            direction[0] = heading[0] * cosine + heading[2] * sine;
            direction[2] = -heading[0] * sine + heading[2] * cosine;
            direction[1] = to_goal[1];
            const float direction_length = length3(direction);
            for (float& component : direction) component /= direction_length;
        }
        for (int axis = 0; axis < 3; ++axis) move[axis] = direction[axis] * step * 0.5f;
    }
    for (int axis = 0; axis < 3; ++axis) sword->vel[axis] = move[axis];
    const float next[3] = {position[0] + move[0], position[1] + move[1], position[2] + move[2]};
    api->shells->set_pos(shell, next);
    return false;
}

// setReturn on the sword: no more hits but the return's own (ours), back toward him
void start_return(dmc4_shell shell, RtFields* sword) {
    sword->state = 3;
    sword->ret_timer = 0.0f;
    sword->vel[0] = sword->vel[1] = sword->vel[2] = 0.0f;
    api->shells->clear_collision(shell);
    api->shells->set_collision(shell, kCol, kAtk, 5.0f, 1);   // the return cuts too (ours)
    sword->col_timer = 0.0f;
}

void rt_update(dmc4_shell shell, void* shell_fields, float dt) {
    auto* sword = static_cast<RtFields*>(shell_fields);
    void* player = api->shells->owner(shell);
    VergilFields* fields = player ? fields_of(player) : nullptr;
    // ours: a failsafe while it's out (states 0-2 have no end of their own): no owner, it goes; an owner that stopped
    // recalling it (round_trip_update not ticking), it comes back by itself
    sword->age += dt;
    if (sword->state != 3) {
        if (!player) {
            api->shells->end(shell);
            return;
        }
        if (sword->age >= kFrame + kOwnerMargin) start_return(shell, sword);
    }
    sword->spin += kSpin;   // per tick, as SE's (not scaled by dt)
    set_spin(shell, sword->yaw + sword->spin);
    sword->spin_sound_timer -= dt;
    if (sword->spin_sound_timer <= 0.0f) {
        shell_sound_here(shell, player, kSoundSpin);   // at the sword's place each time (a following sound would outlive it)
        sword->spin_sound_timer = kSpinSoundFrames;
    }
    if (sword->state == 1 || sword->state == 2) {   // ours: homing on the lock-on target, then staying on it
        rearm(shell, sword, dt);
        float goal[3];
        if (!target_point(sword, goal)) {           // it died or went: hover where the sword is
            sword->state = 0;
            api->shells->get_pos(shell, sword->target);
            return;
        }
        if (sword->state == 1) {
            if (move_to(shell, sword, goal, kSpeed, dt)) sword->state = 2;
        } else {
            api->shells->set_pos(shell, goal);
        }
        return;
    }
    if (sword->state == 0) {
        rearm(shell, sword, dt);
        sword->pull_timer += dt;
        if (sword->pull_timer >= kPullFrame) {
            sword->pull_timer -= kPullFrame;
            api->shells->set_collision(shell, kPullCol, kPullAtk, 5.0f, 1);
        }
        float position[3];
        if (!api->shells->get_pos(shell, position)) return;
        const float to_target[3] = {sword->target[0] - position[0], sword->target[1] - position[1],
                                    sword->target[2] - position[2]};
        const float distance = length3(to_target);
        if (distance < 0.01f) return;   // hovering
        const float step = kSpeed * dt;
        const float share = distance <= step ? 1.0f : step / distance;
        const float next[3] = {position[0] + to_target[0] * share, position[1] + to_target[1] * share,
                               position[2] + to_target[2] * share};
        float wall_hit[3];
        if (api->players->line_cast(position, next, kWallCastFilter, wall_hit)) return;   // a wall: it stays where it is
        api->shells->set_pos(shell, next);
        return;
    }
    // coming back to his centre, still cutting on the way (ours, the user 2026-12-05: SE's return clears the hits)
    rearm(shell, sword, dt);
    sword->ret_timer += dt;
    float goal[3] = {0.0f, 0.0f, 0.0f};
    if (player) {
        const float* player_pos = unit_pos(player);
        goal[0] = player_pos[0]; goal[1] = player_pos[1] + kCenterHeight; goal[2] = player_pos[2];
    }
    if (!player || sword->ret_timer >= kReturnFailsafe || move_to(shell, sword, goal, kReturnSpeed, dt)) {
        if (fields && fields->rt_shell == shell) { fields->rt_out = 0; fields->rt_shell = 0; }
        api->shells->end(shell);
    }
}

void rt_destroy(dmc4_shell shell, void*) {
    void* player = api->shells->owner(shell);
    VergilFields* fields = player ? fields_of(player) : nullptr;
    if (fields && fields->rt_shell == shell) { fields->rt_out = 0; fields->rt_shell = 0; }
}

// setReturn: the player's recall (his clock, or a melee press)
void recall(VergilFields* fields) {
    RtFields* sword = fields->rt_shell ? static_cast<RtFields*>(api->shells->fields(fields->rt_shell)) : nullptr;
    if (!sword) { fields->rt_out = 0; fields->rt_shell = 0; return; }
    if (sword->state == 3) return;
    start_return(fields->rt_shell, sword);
    fields->rt_timer = 0.0f;
}

// setThrow(air): from his feet + O.y straight up to M x O (O = RoundTrip_OffsetPos / RoundTripAir_OffsetPos)
void throw_sword(void* player, VergilFields* fields, bool air) {
    if (fields->rt_out || !rt_ok()) return;
    const float yaw = at<float>(player, pf::kRotNow);
    const float offset_y = air ? -30.0f : 100.0f, offset_z = air ? 240.0f : 800.0f;
    const float* player_pos = unit_pos(player);
    const float start[3] = {player_pos[0], player_pos[1] + offset_y, player_pos[2]};
    const dmc4_shell shell = api->shells->spawn(g_rt_cls, player, start, yaw);
    if (!shell) return;
    auto* sword = static_cast<RtFields*>(api->shells->fields(shell));
    sword->target[0] = player_pos[0] + std::sin(yaw) * offset_z;
    sword->target[1] = player_pos[1] + offset_y;
    sword->target[2] = player_pos[2] + std::cos(yaw) * offset_z;
    sword->yaw = yaw;
    sword->state = 0;
    float lock_point[3];
    if (void* target = api->players->lockon_target(player, lock_point)) {   // ours: home on the lock-on target
        if (alive_enemy(target)) {
            const float* target_pos = unit_pos(target);
            sword->unit = target;
            for (int axis = 0; axis < 3; ++axis) sword->ofs[axis] = lock_point[axis] - target_pos[axis];
            sword->state = 1;
            const float to_target[3] = {lock_point[0] - start[0], lock_point[1] - start[1], lock_point[2] - start[2]};
            const float distance = length3(to_target);
            if (distance > 0.0f) for (int axis = 0; axis < 3; ++axis) sword->vel[axis] = to_target[axis] / distance * kSpeed;
        }
    }
    // a Doppelganger's: the afterimage copy
    api->shells->set_model(shell, is_clone(player) ? wp::kForceEdgeVisionModel : wp::kForceEdgeModel);
    set_spin(shell, yaw);
    api->shells->set_collision(shell, kCol, kAtk, 9999.0f, 1);   // the throw's own group, until the return
    shell_fx(shell, kFxSword, true);
    shell_fx(shell, kFxStay, true);
    fields->rt_out = 1;
    fields->rt_shell = shell;
    fields->rt_timer = kFrame;
}

void rt_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:   // setBasicLandAction(1036)
        snap(player);
        play(player, 0x40C, 4, 3.0f);
        se_turn(player);
        open_cancels(player);
        ++phase;
        break;
    case 1:
        if (window_crossed(player, fields, kSeFree0)) {   // frame 50: away it goes
            throw_sword(player, fields, false);
            ++phase;
        } else if (motion_end(player)) {   // a failsafe: the motion ended without its free0 (no throw)
            api->players->set_action_footwork(player, 5.0f, 1);
            return;
        }
        break;
    case 2:
        if (motion_end(player)) {
            api->players->set_action_footwork(player, 5.0f, 1);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

void rt_air_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    if (phase == 0) {   // setBasicAirAtckAction(0x457, RountTripAir_SpeedY 5, _Gravity -0.2)
        play(player, 0x457, 4, 3.0f);
        clear_speed(player);
        vel_y(player) = 5.0f;
        acc_y(player) = -0.2f;
        api->players->set_inertia_move(player);
        se_turn(player);
        open_cancels(player);
        fields->rt_free2 = 0;
        ++phase;
        end_tick(player, fields);
        return;
    }
    if (phase == 1 && window_crossed(player, fields, kSeFree0)) {   // frames 26-30
        throw_sword(player, fields, true);
        phase = 2;
    }
    // checkEndBasicAirAtckAction: the drift, free2's gravity, landing, the fall at the end
    api->players->calc_speed_xz(player, at<float>(player, pf::kJumpAng));
    if (!fields->rt_free2 && window_crossed(player, fields, kSeFree2)) {
        acc_y(player) = fall_gravity(player);
        fields->rt_free2 = 1;
    }
    if (landed(player)) {
        api->players->set_action_land(player);
        return;
    }
    if (motion_end(player)) {
        api->players->set_action_fall(player, kJumpAtckAfter, 20.0f, vel_y(player), acc_y(player));
        return;
    }
    end_tick(player, fields);
}

// command 30 (CMD_CHARGE_SHORT_OFF150, the melee charge release): his own hold (dmc4_hook API 24 set_command_hold: his
// players read their own copy of the command, other characters keep the game's 150). SE's
// uPlayerVergil::setupOtherParameter writes RoundTrip_ChargeFrame (60) into the shared table; ours is longer: kHold (the
// user, 2026-12-05: "another 0.5-1s" on SE's 60)
constexpr int kRoundTripCommand = 30;
constexpr uint16_t kHold = 105;       // ticks: SE's 60 + 0.75 s

} // namespace

void register_round_trip() {
    for (const auto& row : kRtRows) api->players->add_move_row(self, character, row);
    api->players->set_command_hold(self, character, kRoundTripCommand, kHold);
    api->players->add_move(self, character, fe::kIdRoundTrip, &rt_tick);
    api->players->add_move(self, character, fe::kIdRoundTripAir, &rt_air_tick);
    if (api->shells) {
        dmc4_shell_class shell_class = {};
        shell_class.size = sizeof shell_class;
        shell_class.name = "RoundTripSword";
        shell_class.fields_size = sizeof(RtFields);
        shell_class.update = rt_update;
        shell_class.destroy = rt_destroy;
        g_rt_cls = api->shells->register_class(self, &shell_class);
    }
}

// every tick (slot 146): the sword's clock and the recall (updateRoundTrip: the timer, or a melee press with Force Edge
// selected; the press also starts RT Return through its row)
void round_trip_update(void* player, VergilFields* fields) {
    if (!fields->rt_out) return;
    if (!fields->rt_shell || !api->shells->fields(fields->rt_shell)) {
        fields->rt_out = 0;
        fields->rt_shell = 0;
        return;
    }
    fields->rt_timer -= delta(player);
    const bool press = held_weapon(player) == wp::kForceEdge && pressed(player, kBtnMelee);
    if (fields->rt_timer <= 0.0f || press) recall(fields);
}

// Round Trip's charge effects on the held sword, each tick (fe_charge_fx_update, drive.cpp, calls it; SE
// uPlayerVergil::updateRoundTripEffect 0x4EE5B0): melee held with Force Edge in hand (SE getCmdTameTime of command 30)
// for RountTrip_EffectFrame (30) ticks: 0x4C on the sword (kFxRoundTrip); at the full hold (the command's, kHold): it
// fades, 0x55 and 0x4D (kFxRoundTrip). While the hold or Round Trip (63 / 64) is on; else they fade (killed when Force
// Edge isn't held). Ours: they also end once the sword is thrown (our thrown sword is a shell, the attached model
// hidden), and not for a melee hold that charges Drive or ran through Over Drive (rt_drive_hold, slots.cpp: it can't
// throw). Sounds (style bank, on him; SE updateRoundTripEffect / resetRoundTripEffect 0x4EDF50): the charge loop 0x4C
// with the first glow, 0x4E at the full hold (the loop plays on), the loop stopped when the effects reset. Not ported:
// hiding the effects while he is see-through (setEffectTransId).
void round_trip_charge_fx_update(void* player, VergilFields* fields) {
    constexpr int kSoundChargeLoop = 0x4C, kSoundChargeFull = 0x4E;
    constexpr int kFxIndexGlow = 0x4C, kFxIndexFullFlash = 0x55, kFxIndexFullGlow = 0x4D;
    constexpr uint16_t kEffectFrame = 30;   // RountTrip_EffectFrame
    const bool force_edge = held_weapon(player) == wp::kForceEdge;
    // counted per tick, not by delta (as the command's own hold count)
    fields->fe_hold = force_edge && melee_held(player) ? (uint16_t)(fields->fe_hold < 0xFFFF ? fields->fe_hold + 1 : 0xFFFF) : 0;
    void* sword = force_edge_model(player);
    const uint32_t atck = in_action(player, kActAttack) ? at<uint32_t>(player, pf::kAtckId) : 0;
    const bool in_round_trip = atck == fe::kIdRoundTrip || atck == fe::kIdRoundTripAir;
    const bool charging = force_edge && !fields->rt_out && sword && !fields->rt_drive_hold &&
                          (fields->fe_hold > 0 || in_round_trip);
    if (!charging) {
        if (fields->rt_fx_phase > 0) {
            if (force_edge) player_fx_end(player, kFxRoundTrip);
            else player_fx_kill(player, kFxRoundTrip);
            stop_loop_sound(player, kBankStyle, kSoundChargeLoop);
        }
        fields->rt_fx_phase = 0;
    } else if (fields->rt_fx_phase == 0 && fields->fe_hold >= kEffectFrame) {
        model_fx(player, sword, kFxIndexGlow, kFxRoundTrip);
        play_loop_sound(player, kBankStyle, kSoundChargeLoop);
        fields->rt_fx_phase = 1;
    } else if (fields->rt_fx_phase == 1 && fields->fe_hold >= kHold) {
        player_fx_end(player, kFxRoundTrip);
        model_fx(player, sword, kFxIndexFullFlash, -1);
        model_fx(player, sword, kFxIndexFullGlow, kFxRoundTrip);
        play_sound(player, kBankStyle, kSoundChargeFull);
        fields->rt_fx_phase = 2;
    }
}
