// swords.cpp: the summoned swords (V4.3): the single sword's shell and its shots (SE cSSwordCtrl::update / checkShot,
// uPlVergilShell_SummonsSword), and the gun commands that make the formations (SE's command checks; the formations
// themselves: formations.cpp), with Trick Forward's input, which shares Heavy Rain's.
#include "vergil.hpp"

int g_sword_cls = -1;

namespace {

// the single sword's sounds (style bank, through their owner's banks; SE uPlVergilShell_SummonsSword::setPhase 0x518270 /
// hitMessage 0x517790 / setEfct 0x517370 / update 0x5189C0, deleteSSwordCircle; Vibed/RE/sound_use_vergil.md section 2)
constexpr int kSoundAppear = 0x122;          // a sword appears (msse 290 df_genri_appear)
constexpr int kSoundBreak = 0x123;           // a sword breaks / hits / ends (msse 291 df_genei_broken; formations.cpp too)
constexpr int kSoundShot = 0x124;            // the single sword's shot, at the sword
constexpr int kSoundCircleRelease = 0x140;   // deleteSSwordCircle 0x4F5E60: Circle's release, on him

constexpr uint32_t kPoseGun = 1;   // mPose.stat POSE_ST_GUN


} // namespace

// a shell turned toward `point` (NULL: along his facing): `direction` = the unit vector, the shell looking along it;
// both left as they were when the shell is on the point (formations.cpp's Assault swords use it too)
void shell_aim_at(dmc4_shell shell, void* player, const float* point, float direction[3]) {
    float toward[3];
    if (point) {
        float shell_pos[3];
        api->shells->get_pos(shell, shell_pos);
        for (int axis = 0; axis < 3; ++axis) toward[axis] = point[axis] - shell_pos[axis];
    } else {
        const float yaw = at<float>(player, pf::kRotNow);
        toward[0] = std::sin(yaw); toward[1] = 0.0f; toward[2] = std::cos(yaw);
    }
    const float length = length3(toward);
    if (length < 1e-3f) return;
    for (int axis = 0; axis < 3; ++axis) direction[axis] = toward[axis] / length;
    api->shells->look_along(shell, direction);
}

// where spot `index` is for him now: his position + SSword_Pos[index] turned by his yaw (x right, y up, z ahead)
void ss_spot(void* player, int index, float out[3]) {
    offset_by_yaw(unit_pos(player), at<float>(player, pf::kRotNow), ss::kPos[index], out);
}

// calcVelocityForTarget 0x517B30: towards the lock-on (soft) target's point, else his facing. It asks the game's
// getLockOnTarget on each tick of the aim, as SE's does (12 ticks a sword; no read-only soft target in the game)
void sword_aim(dmc4_shell shell, SwordFields* sword, float dt) {
    const LockPick target = lock_pick(sword->player, true, true);
    if (!target) {
        sword->target = nullptr;
        shell_aim_at(shell, sword->player, nullptr, sword->dir);
        return;
    }
    // ours: the target's speed over the aim ticks, then the point it will be at when the sword gets there
    if (target.unit == sword->target && dt > 0.0f) {
        float speed[3];
        for (int axis = 0; axis < 3; ++axis) speed[axis] = (target.point[axis] - sword->target_last[axis]) / dt;
        if (length3(speed) > ss::kLeadMaxSpeed) for (float& value : speed) value = 0.0f;   // a warp, not a speed
        for (int axis = 0; axis < 3; ++axis)
            sword->target_speed[axis] += (speed[axis] - sword->target_speed[axis]) * ss::kLeadSmooth;
    } else {
        for (float& value : sword->target_speed) value = 0.0f;
    }
    sword->target = target.unit;
    std::memcpy(sword->target_last, target.point, sizeof sword->target_last);
    float shell_pos[3], aim_point[3];
    api->shells->get_pos(shell, shell_pos);
    float toward[3];
    for (int axis = 0; axis < 3; ++axis) toward[axis] = target.point[axis] - shell_pos[axis];
    const float flight = length3(toward) / ss::kSpeed + (sword->frame > 0.0f ? sword->frame : 0.0f);
    for (int axis = 0; axis < 3; ++axis) aim_point[axis] = target.point[axis] + sword->target_speed[axis] * flight;
    shell_aim_at(shell, sword->player, aim_point, sword->dir);
}

// ours: the flying sword turns toward its target by at most kHomingTurn degrees a frame, while the target is ahead
void sword_home(dmc4_shell shell, SwordFields* sword, float dt) {
    if (!sword->target || !alive_enemy(sword->target)) return;
    float center[3], shell_pos[3], toward[3];
    api->game->center(sword->target, center);
    api->shells->get_pos(shell, shell_pos);
    for (int axis = 0; axis < 3; ++axis) toward[axis] = center[axis] + sword->target_offset[axis] - shell_pos[axis];
    const float distance = length3(toward);
    if (distance < 1.0f) return;
    for (float& value : toward) value /= distance;
    float cosine = sword->dir[0] * toward[0] + sword->dir[1] * toward[1] + sword->dir[2] * toward[2];
    cosine = cosine > 1.0f ? 1.0f : (cosine < -1.0f ? -1.0f : cosine);
    const float angle = std::acos(cosine) * 57.29578f;
    if (angle < 0.01f || angle > ss::kHomingCone) return;
    const float share = ss::kHomingTurn * dt >= angle ? 1.0f : ss::kHomingTurn * dt / angle;
    float heading[3];
    for (int axis = 0; axis < 3; ++axis) heading[axis] = sword->dir[axis] + (toward[axis] - sword->dir[axis]) * share;
    const float heading_length = length3(heading);
    if (heading_length < 1e-3f) return;
    for (int axis = 0; axis < 3; ++axis) sword->dir[axis] = heading[axis] / heading_length;
    const float velocity[3] = {sword->dir[0] * ss::kSpeed, sword->dir[1] * ss::kSpeed, sword->dir[2] * ss::kSpeed};
    api->shells->set_velocity(shell, velocity, 1);
    api->shells->look_along(shell, sword->dir);
}

void sword_update(dmc4_shell shell, void* fields_memory, float dt) {
    auto* sword = static_cast<SwordFields*>(fields_memory);
    switch (sword->phase) {
    case 1:   // aim, then the shot (setPhase 2): straight, no homing; its hit group lasts the flight
        if (!sword->fixed_dir) sword_aim(shell, sword, dt);
        sword->frame -= dt;
        if (sword->frame <= 0.0f) {
            const float velocity[3] = {sword->dir[0] * ss::kSpeed, sword->dir[1] * ss::kSpeed, sword->dir[2] * ss::kSpeed};
            api->shells->set_velocity(shell, velocity, 1);
            api->shells->set_collision(shell, ss::kCol[ss::kLv], sword->atk_entry ? sword->atk_entry : ss::kAtk[ss::kLv],
                                       9999.0f, 0);
            shell_fx(shell, 0x0E, true);   // the trail
            shell_sound_here(shell, sword->player, kSoundShot);
            sword->time = 0.0f;
            sword->max_time = ss::kRange[ss::kLv] / ss::kSpeed;
            sword->phase = 2;
            if (sword->fixed_dir) {
                sword->target = nullptr;
            } else if (sword->target && alive_enemy(sword->target)) {   // homing aims at the same spot on it
                float center[3];
                api->game->center(sword->target, center);
                for (int axis = 0; axis < 3; ++axis) sword->target_offset[axis] = sword->target_last[axis] - center[axis];
            }
        }
        break;
    case 2:   // out of range: it vanishes
        sword_home(shell, sword, dt);
        sword->time += dt;
        if (sword->time > sword->max_time) { shell_fx(shell, 0x10, false); api->shells->end(shell); }
        break;
    case 3:   // stuck: until its time is up or the enemy goes
        sword->frame -= dt;
        if (sword->frame <= 0.0f || !api->shells->stuck_to(shell)) {
            shell_fx(shell, 0x0F, false);
            shell_sound_here(shell, sword->player, kSoundBreak);   // SE update: the stab's end, at its stuck place
            api->shells->end(shell);
        }
        break;
    }
}

// hitMessage: it sticks where the struck body lets weapons stick (Lucifer's flag, SE isWeaponStick), else it breaks
void sword_hit(dmc4_shell shell, void* fields_memory, const dmc4_shell_hit* hit) {
    auto* sword = static_cast<SwordFields*>(fields_memory);
    if (sword->phase != 2) return;
    api->shells->set_velocity(shell, nullptr, 0);
    api->shells->clear_collision(shell);
    if (!hit->victim || !hit->can_stick) {
        shell_fx(shell, 0x0F, false);   // it breaks (setEfct: 0x0F + SE 0x123)
        shell_sound_here(shell, sword->player, kSoundBreak);
        api->shells->end(shell);
        return;
    }
    api->shells->set_pos(shell, hit->pos);
    if (!api->shells->stick(shell, hit->victim, hit->pos)) {
        api->shells->end(shell);
        return;
    }
    sword->phase = 3;
    sword->frame = ss::kStabFrame[ss::kLv];
    // SSword_StabNumMax: with more stuck in this enemy, the one with the least time left goes
    dmc4_shell listed[64];
    const int listed_count = api->shells->list(g_sword_cls, sword->player, listed, 64);
    int stuck = 0;
    dmc4_shell oldest = 0;
    float least = 1e9f;
    for (int index = 0; index < listed_count && index < 64; ++index) {
        auto* other = static_cast<SwordFields*>(api->shells->fields(listed[index]));
        if (!other || other->phase != 3 || api->shells->stuck_to(listed[index]) != hit->victim) continue;
        ++stuck;
        if (other->frame < least) { least = other->frame; oldest = listed[index]; }
    }
    if (stuck > ss::kStabMax && oldest) api->shells->end(oldest);
}

void sword_wall(dmc4_shell shell, void* fields_memory, const float*, const float*) {
    shell_fx(shell, 0x0F, false);   // setWallHit / setEfct: it breaks on the stage
    shell_sound_here(shell, static_cast<SwordFields*>(fields_memory)->player, kSoundBreak);
    api->shells->end(shell);
}

// a thrown sword (ours: the air taunt, slots.cpp): the single sword, appearing at `offset` in his frame (x right, y up, z
// ahead) and flying at once along `direction`, no aim; its hit is pl030Shl.atk `atk_entry` on the single sword's group
void ss_throw(void* player, const float offset[3], const float direction[3], int atk_entry) {
    if (g_sword_cls < 0) return;
    float pos[3];
    offset_by_yaw(unit_pos(player), at<float>(player, pf::kRotNow), offset, pos);
    const dmc4_shell shell = api->shells->spawn(g_sword_cls, player, pos, at<float>(player, pf::kRotNow));
    if (!shell) return;
    auto* sword = static_cast<SwordFields*>(api->shells->fields(shell));
    sword->player = player;
    sword->index = ss::kFirstIndex;
    sword->phase = 1;
    sword->frame = 0.0f;   // no wait: the first update shoots
    sword->atk_entry = (uint8_t)atk_entry;
    sword->fixed_dir = 1;
    for (int axis = 0; axis < 3; ++axis) sword->dir[axis] = direction[axis];
    api->shells->set_model(shell, ss::kModel);
    api->shells->look_along(shell, sword->dir);
    shell_fx(shell, 0x11, true);
    shell_fx(shell, 0x0D, true);
    play_sound(player, kBankStyle, kSoundAppear, nullptr, -1, pos);
}

// ---- the commands (form_inputs) ----

// the stick against the target: 0 at rest, 1 forward, 2 back, 3 sideways (SE checkCmdLever: against the lock-on
// target, else his facing). Every tick: only the target the lock-on holds, read (held_lockon_yaw); asking the game's
// getLockOnTarget here picked a target as it went and ate his target switches while he moved
int lever(void* player) {
    if (!at<uint32_t>(player, pf::kStickDir)) return 0;
    float reference = at<float>(player, pf::kRotNow);
    if (lock_held(player)) held_lockon_yaw(player, &reference);
    const float off = std::fabs(rad_clamp(at<float>(player, pf::kStickYaw) - reference));
    return off < 0.785398f ? 1 : off > 2.356194f ? 2 : 3;
}

// Trick Forward (ours; slots.cpp): back, then forward within kRainCmd (15) frames of letting back go, then style with the
// stick still forward, at most kTrickFwdWindow frames after it got there (the user, 2026-12-12: the 15-frame grace was
// "a bit too sticky", whatever the stick did after). Checked in the row itself: forward reached on the press's own tick
// counts (form_inputs runs in the tick's update, and lock-on + forward Trick Up took that press)
constexpr float kTrickFwdWindow = 8.0f;
bool trick_forward_ready(void* player, const VergilFields* fields) {
    if (!lock_held(player) || lever(player) != 1) return false;
    if (fields->back_timer > 0.0f) return true;   // forward this very tick: form_inputs hasn't seen it yet
    return fields->rain_timer > fm::kRainCmd - kTrickFwdWindow;
}
void trick_forward_used(VergilFields* fields) {
    fields->rain_timer = 0.0f;   // the command is used up (no Heavy Rain from a gun press after it)
    fields->back_timer = 0.0f;
}

// the commands, each tick (SE's command checks: an ON60 command fires on the tick the hold reaches its frame)
void form_inputs(void* player, VergilFields* fields) {
    const float dt = delta(player);
    const float hold_before = fields->gun_hold;
    const int stick = lever(player);
    const bool locked = lock_held(player);
    fields->cmd = fm::kNone;
    if (gun_held(player)) {
        fields->gun_hold += dt;
    } else {
        if (fields->gun_hold > 0.0f) fields->circle_enable = 1;   // updateEnableCircle: set on the release
        fields->gun_hold = 0.0f;
    }
    auto reached = [&](float hold_frames) { return hold_before < hold_frames && fields->gun_hold >= hold_frames; };
    if (locked && stick == 2 && reached(fm::kGalePush)) fields->cmd = fm::kGale;
    else if (locked && stick == 1 && reached(fm::kAsPush)) fields->cmd = fm::kAssault;
    else if (stick == 0 && reached(fm::kCirPush)) fields->cmd = fm::kCircle;
    else if (locked && stick != 0 && reached(fm::kCirPushAny)) fields->cmd = fm::kCircle;
    // Rain: back, then forward within 15 frames of letting back go, then the gun
    if (fields->back_timer > 0.0f) fields->back_timer -= dt;
    if (fields->rain_timer > 0.0f) fields->rain_timer -= dt;
    if (locked && stick == 2) fields->back_timer = fm::kRainCmd;
    else if (locked && stick == 1 && fields->back_timer > 0.0f) {
        fields->rain_timer = fm::kRainCmd;
        fields->back_timer = 0.0f;
    }
    // ... with the stick still forward and at most kTrickFwdWindow frames after it got there, as Trick Forward (the
    // user, 2026-12-13: Heavy Rain's input had "the same sticky grace period" as Trick Forward's)
    if (fields->rain_timer > fm::kRainCmd - kTrickFwdWindow && locked && stick == 1 && pressed(player, kBtnGun)) {
        fields->cmd = fm::kRain;
        fields->rain_timer = 0.0f;
    }
    // Circle's delete (updateDeleteCircle 0x4F71B0): with a circle out, the gun released, then held 80 frames
    dmc4_shell circle[16];
    const int circle_count = forms(player, fm::kCircle, circle, 16);
    if (!circle_count) { fields->circle_released = 0; fields->circle_push = 0.0f; return; }
    if (!gun_held(player)) { fields->circle_released = 1; fields->circle_push = 0.0f; return; }
    if (!fields->circle_released) return;
    fields->circle_push += dt;
    if (fields->circle_push >= fm::kCirPushShot) {   // deleteSSwordCircle: setPreShoot on each, the first marked for the
        bool marked = false;                     // release's whoosh at its shot (mShotSound); 0x140 on him
        for (int index = 0; index < circle_count && index < 16; ++index) {
            auto* form = static_cast<FormFields*>(api->shells->fields(circle[index]));
            if (form && form->phase < 3) {
                form->phase = 3;
                form->frame = fm::kCirRotStop;
                if (!marked) { form->shot_sound = 1; marked = true; }
            }
        }
        play_sound(player, kBankStyle, kSoundCircleRelease);
        fields->circle_released = 0;
        fields->circle_push = 0.0f;
    }
}

// cSSwordCtrl::update: the cool-down, and back to the first spot after a pause
void ss_update(void* player, VergilFields* fields) {
    const float dt = delta(player);
    if (fields->ss_interval > 0.0f) fields->ss_interval -= dt;
    fields->ss_idle += dt;
    if (fields->ss_idle >= ss::kIdleReset) fields->ss_index = ss::kFirstIndex;
    form_inputs(player, fields);
}

// cSSwordCtrl::checkShot: a reserved formation, then a reserved shot once the cool-down is over
void ss_check_shot(void* player, VergilFields* fields) {
    if (fields->form_reserve && g_form_cls >= 0) {
        const uint8_t kind = fields->form_reserve;
        fields->form_reserve = 0;
        form_create(player, kind);
    }
    if (!fields->ss_reserve || fields->ss_interval > 0.0f || g_sword_cls < 0) return;
    fields->ss_reserve = 0;
    const int spot = fields->ss_index <= ss::kFirstIndex ? fields->ss_index : ss::kFirstIndex;
    float pos[3];
    ss_spot(player, spot, pos);
    const dmc4_shell shell = api->shells->spawn(g_sword_cls, player, pos, at<float>(player, pf::kRotNow));
    if (shell) {
        auto* sword = static_cast<SwordFields*>(api->shells->fields(shell));
        sword->player = player;
        sword->index = (uint8_t)spot;
        sword->phase = 1;
        sword->frame = ss::kShotFrame;
        api->shells->set_model(shell, ss::kModel);
        sword_aim(shell, sword, 0.0f);
        shell_fx(shell, 0x11, true);   // its aura (kept)
        shell_fx(shell, 0x0D, true);   // it appears
        play_sound(player, kBankStyle, kSoundAppear, nullptr, -1, pos);   // SE setPhase(PHASE_WAIT), where it appears
    }
    fields->ss_index = (uint8_t)((spot + 1) % 6);
    fields->ss_interval = ss::kInterval[ss::kLv];
    fields->ss_idle = 0.0f;
    // setPoseHold(SSword_PoseFrame), not during an attack (checkShot): his override (0x4E5B10) only on the ground, with
    // a lock-on turn of 0.419 rad a tick (at the shot: lockon_yaw may pick a target), then uPlayer's (0x9A0870): the gun
    // pose (mPose.stat = POSE_ST_GUN) held that long (its hold timer): his lock-on stance plays while he shoots
    // ours (the user, 2026-12-17): only with the lock-on held; without it the gun pose made him strafe as if locked on
    if (!in_action(player, kActAttack) && lock_held(player) && vel_y(player) <= 0.0f && api->players->is_land(player)) {
        float yaw;
        if (lockon_yaw(player, &yaw)) rotate_request(player, yaw, trick::kTurnLockOn);
        at<uint32_t>(player, pf::kPoseStat) = kPoseGun;
        at<float>(player, pf::kPoseHold) = ss::kPoseFrame;
    }
}
