// drive.cpp: Force Edge's Drive and Over Drive (V5.2; SE moveAtck_FE_Drive 0x4DA840 / _OverDrive 0x4DA7A0, the shell
// uPlVergilShell_Drive create 0x50E990 / setup 0x50F9E0 / update 0x50EC50; the brief in Vibed/Vergil/v5_weapons.md).
// Over Drive (76): style held + melee (command 81): two fast crossed waves (rolled +-30 degrees, 95 cm a tick, 9 m: SE's
// 6 m x 1.5, ours), 75 cm up, aimed at the lock-on target (else 5 degrees up), each stopping at its first hit (lingering 6
// ticks); with lock-on held they go for the held target wherever it is and turn toward it in flight (ours). Drive (75):
// melee during Over Drive's C_NORM0 window: a wind-up, then a charge while melee is held (level 1 at 60 ticks, 2 at 180,
// released at 600), then a ground wave (8 cm a tick; 840 / 1350 / 2250 cm by level, SE's x 3) that follows the floor and
// goes through enemies, hitting each again every 10 ticks. Concentration-scaled values at level 2.
// SE's same-time push into Over Drive (style pressed with melee held as Force Edge's A / B combo starts) and our other
// ways in are same_time_push. Drive's charge effects on the sword are fe_charge_fx_update below (Round Trip's are
// roundtrip.cpp's). Not ported: the boss distances, the hidden 0x10000000 ground query.
#include "vergil.hpp"

#include <cmath>

namespace {

constexpr float kChargeLv2 = 60.0f, kChargeLv3 = 180.0f, kChargeMax = 600.0f;   // Drive_ChargeLv2 / Lv3 / Max
constexpr float kDriveSpeed = 8.0f, kOdSpeed = 95.0f;                           // Drive_Speed, OverDrive_Speed1 / 2
// Drive_Dist[level] is SE's 280 / 450 / 750; ours x3 (the user, 2026-12-12: "could keep the extended overdrive range": what
// they call Over Drive is this charged ground wave)
constexpr float kDriveDist[3] = {840.0f, 1350.0f, 2250.0f};
// OverDrive_Dist is SE's 600; ours x1.5 (the user, 2026-12-12: "drive should have more range", meaning these fast waves:
// the charged ground wave keeps SE's distances)
constexpr float kOdDist = 900.0f;
// ours: with lock-on held the fast waves follow the held target (the user, 2026-12-12: "aims at the enemy instead of firing
// at a fixed angle if locked on", "doesn't track"): each turns toward the target's lock-on point by up to this much a
// tick (95 cm a tick: about 9 ticks of flight), and goes on straight once within kTrackReach of it
constexpr float kTrackTurn = 0.13962634f;   // 8 degrees a tick
constexpr float kTrackReach = 100.0f;
constexpr float kDriveCol = 10.0f, kOdCol = 6.0f;   // Drive_ColFrame, OverDrive_ColFrame[Concentration 2]
constexpr float kOdRest = 6.0f;                      // OverDrive_RestFrame
constexpr float kHeight = 75.0f;                     // the waves' height over the floor (height_0)
constexpr float kWallProbe = 10.0f;                  // the wall rays' height over the wave's floor
constexpr float kOdRoll = 0.5235988f;                // Over Drive's waves rolled +-30 degrees about their direction
constexpr float kAimCone = 0.99619f;                 // isTarget: within 5 degrees of his facing (its cosine)
constexpr float kAimMaxRise = 1.0471976f;            // ... and at most 60 degrees up
constexpr float kOdUpCos = 0.9961947f, kOdUpSin = 0.0871557f;   // Over Drive without a target: 5 degrees up
constexpr int kDriveGroup = 13, kOdGroup = 12, kDriveAtk = 20, kOdAtk1 = 23, kOdAtk2 = 26;   // pl030Shl
// SE effect list 0x39 indices (kFxDrive is the registered id of the charge glow, vergil.hpp FxId)
constexpr int kFxIndexDriveWave = 0x52, kFxIndexOdWave = 0x4A, kFxIndexDriveEnd = 0x54, kFxIndexOdEnd1 = 0x53,
              kFxIndexOdEnd2 = 0x57, kFxIndexDriveCharge = 0x49, kFxIndexDriveLevel = 0x4B;
// line_cast filters: walls, the floor under the ground wave (getGroundTri), what an Over Drive wave lands on
constexpr uint32_t kWallFilter = 0x40000, kGroundFilter = 0x20200, kLandFilter = 0x7F00;
// sounds (style bank). SE moveAtck_FE_Drive 0x4DA840: the charge loop (msse 103 Drivetameloop) on the sword as the charge
// motion 1082 starts, a chime there at each level, the loop stopped on the release (1083). SE uPlVergilShell_Drive::setEfct
// 0x50F300 (the wave's end effect): 0xA5 where the ground wave ends, 0xA4 where an Over Drive wave ends
constexpr int kSoundChargeLoop = 0x65, kSoundChargeLevel = 0x4F, kSoundDriveEnd = 0xA5, kSoundOverDriveEnd = 0xA4;
// VergilFields::drive_level in Over Drive: the waves sent
constexpr uint8_t kOdWave1Sent = 1, kOdWave2Sent = 2;
// SE's same-time push (updateSameTimePushTimer): the window's ticks after a pushable move starts
constexpr float kPushWindow = 2.0f;
constexpr uint32_t kIdYamatoComboFirst = 1, kIdYamatoComboLast = 4;   // the Yamato's A combo hits 1-4
// mMotCncl's C_GUN window (the trick window) and its mStat (2 = open)
constexpr int kCnclGun = 6;
constexpr uintptr_t kMotCnclGunStat = pf::kMotCncl + kCnclGun * 0x2C + 4;

const uint32_t kRows[2][14] = {
    // Over Drive: COMMAND 81 (style held + melee), etc 14 (sword not thrown, not in Over Drive), ground, C_COMMAND
    {2, fe::kIdOverDrive, 7, 1, 0x51, 0xC, 0xFFFFFFFF, 0xE, 1, 0x03000001, 0, 0, 0, 0},
    // Drive: melee, cancel only: C_NORM0 open and the attack is Over Drive (76)
    {0, fe::kIdDrive, 2, 0, 0, 0xC, 0xFFFFFFFF, 0xD, 1, 0x00000001, 0x4C000002, 0, 0, 0},
};

int g_drive_cls = -1;

struct DriveFields {
    float vel[3];       // unit direction
    float speed, max_time, timer, col_timer, col_frame, rest;
    uint8_t index;      // 0 Drive, 1 / 2 Over Drive's waves
    uint8_t lv;
    uint8_t grounded;   // following the floor (SE mIsWall)
    uint8_t ending;     // lingering after its end
    uint8_t hit;
    uint8_t pad[3];
    float roll;            // the wave's roll about its direction (+-30 degrees), kept when it turns
    void* target;          // the enemy it follows (null = straight on)
    float target_offset[3];   // the lock-on point's height over the enemy's position, at the throw
};

bool style_held(void* player) { return (at<uint32_t>(player, pf::kBtnOn) & kBtnStyle) != 0; }

// the shell turned so +z runs along `direction` (+y up), then rolled about it (setOrientationZY, then the waves' +-30
// degrees)
void orient(dmc4_shell shell, const float* direction, float roll) {
    float forward[3] = {direction[0], direction[1], direction[2]};
    const float forward_length = length3(forward);
    for (float& component : forward) component /= forward_length;
    float side[3] = {forward[2], 0.0f, -forward[0]};   // up x forward
    float side_length = length3(side);
    if (side_length < 1e-4f) { side[0] = 1.0f; side[1] = side[2] = 0.0f; side_length = 1.0f; }
    for (float& component : side) component /= side_length;
    float up[3] = {forward[1] * side[2] - forward[2] * side[1], forward[2] * side[0] - forward[0] * side[2],
                   forward[0] * side[1] - forward[1] * side[0]};
    if (roll != 0.0f) {
        const float cosine = std::cos(roll), sine = std::sin(roll);
        float rolled_side[3], rolled_up[3];
        for (int axis = 0; axis < 3; ++axis) {
            rolled_side[axis] = side[axis] * cosine + up[axis] * sine;
            rolled_up[axis] = -side[axis] * sine + up[axis] * cosine;
        }
        for (int axis = 0; axis < 3; ++axis) { side[axis] = rolled_side[axis]; up[axis] = rolled_up[axis]; }
    }
    // the rotation with columns side, up, forward as a quaternion (x y z w)
    const float m00 = side[0], m10 = side[1], m20 = side[2], m01 = up[0], m11 = up[1], m21 = up[2], m02 = forward[0],
                m12 = forward[1], m22 = forward[2];
    float quaternion[4];
    const float trace = m00 + m11 + m22;
    if (trace > 0.0f) {
        const float scale = std::sqrt(trace + 1.0f) * 2.0f;
        quaternion[3] = 0.25f * scale; quaternion[0] = (m21 - m12) / scale; quaternion[1] = (m02 - m20) / scale;
        quaternion[2] = (m10 - m01) / scale;
    } else if (m00 > m11 && m00 > m22) {
        const float scale = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        quaternion[3] = (m21 - m12) / scale; quaternion[0] = 0.25f * scale; quaternion[1] = (m01 + m10) / scale;
        quaternion[2] = (m02 + m20) / scale;
    } else if (m11 > m22) {
        const float scale = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        quaternion[3] = (m02 - m20) / scale; quaternion[0] = (m01 + m10) / scale; quaternion[1] = 0.25f * scale;
        quaternion[2] = (m12 + m21) / scale;
    } else {
        const float scale = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        quaternion[3] = (m10 - m01) / scale; quaternion[0] = (m02 + m20) / scale; quaternion[1] = (m12 + m21) / scale;
        quaternion[2] = 0.25f * scale;
    }
    api->shells->set_rot(shell, quaternion);
}

// getGroundTri: a ray down through `position` from +step to -step; true = floor found more than 0.01 away
bool ground_at(const float* position, float step, float* floor_hit) {
    const float from[3] = {position[0], position[1] + step, position[2]};
    const float to[3] = {position[0], position[1] - step, position[2]};
    if (!api->players->line_cast(from, to, kGroundFilter, floor_hit)) return false;
    const float drop[3] = {floor_hit[0] - from[0], floor_hit[1] - from[1], floor_hit[2] - from[2]};
    return length3(drop) > 0.01f;
}

// setEfct: its end effect; Drive goes now, Over Drive's waves linger 6 ticks (still hitting)
void finish(dmc4_shell shell, DriveFields* wave) {
    if (wave->ending) return;
    wave->ending = 1;
    shell_fx(shell, wave->index == 0 ? kFxIndexDriveEnd : wave->index == 1 ? kFxIndexOdEnd1 : kFxIndexOdEnd2, false);
    shell_sound_here(shell, api->shells->owner(shell), wave->index == 0 ? kSoundDriveEnd : kSoundOverDriveEnd);
    if (wave->index == 0) api->shells->end(shell);
    else wave->rest = kOdRest;
}

void rearm(dmc4_shell shell, DriveFields* wave, float dt) {
    wave->col_timer += dt;
    if (wave->col_timer < wave->col_frame) return;
    wave->col_timer -= wave->col_frame;
    const int group = wave->index == 0 ? kDriveGroup : kOdGroup;
    const int attack = wave->index == 0 ? kDriveAtk + wave->lv : wave->index == 1 ? kOdAtk1 : kOdAtk2;
    api->shells->set_collision(shell, group, attack, wave->col_frame, 1);
}

// A fast wave turns toward its target's lock-on point, kTrackTurn at most a tick (level only once it follows the floor)
void track(dmc4_shell shell, DriveFields* fields, const float* wave_pos) {
    if (!alive_enemy(fields->target)) { fields->target = nullptr; return; }
    const float* enemy_pos = unit_pos(fields->target);
    float wanted[3];
    for (int axis = 0; axis < 3; ++axis) wanted[axis] = enemy_pos[axis] + fields->target_offset[axis] - wave_pos[axis];
    if (fields->grounded) wanted[1] = 0.0f;
    const float distance = length3(wanted);
    if (distance < kTrackReach) { fields->target = nullptr; return; }
    for (float& component : wanted) component /= distance;
    float heading[3] = {fields->vel[0], fields->vel[1], fields->vel[2]};
    if (fields->grounded) {
        heading[1] = 0.0f;
        const float heading_length = length3(heading);
        if (heading_length < 1e-4f) return;
        for (float& component : heading) component /= heading_length;
    }
    float cosine = heading[0] * wanted[0] + heading[1] * wanted[1] + heading[2] * wanted[2];
    cosine = cosine > 1.0f ? 1.0f : cosine < -1.0f ? -1.0f : cosine;
    const float angle = std::acos(cosine);
    if (angle < 1e-4f) return;
    if (angle <= kTrackTurn) {
        for (int axis = 0; axis < 3; ++axis) fields->vel[axis] = wanted[axis];
    } else {   // slerp from the heading toward the wanted direction by kTrackTurn
        const float sine = std::sin(angle);
        const float keep = std::sin(angle - kTrackTurn) / sine, take = std::sin(kTrackTurn) / sine;
        for (int axis = 0; axis < 3; ++axis) fields->vel[axis] = heading[axis] * keep + wanted[axis] * take;
        const float new_length = length3(fields->vel);
        for (float& component : fields->vel) component /= new_length;
    }
    orient(shell, fields->vel, fields->roll);
}

void drive_update(dmc4_shell shell, void* shell_fields, float dt) {
    auto* wave = static_cast<DriveFields*>(shell_fields);
    if (wave->ending) {
        rearm(shell, wave, dt);
        wave->rest -= dt;
        if (wave->rest <= 0.0f) api->shells->end(shell);
        return;
    }
    if (wave->hit && wave->index != 0) { finish(shell, wave); return; }   // Over Drive's waves stop at their first hit
    wave->timer += dt;
    if (wave->timer > wave->max_time) { finish(shell, wave); return; }
    float position[3];
    if (!api->shells->get_pos(shell, position)) return;
    if (wave->target) track(shell, wave, position);
    const float step = wave->speed * dt;
    float next[3] = {position[0] + wave->vel[0] * step, position[1] + wave->vel[1] * step, position[2] + wave->vel[2] * step};
    const float lift = wave->index ? -kHeight : 0.0f;   // the floor under the wave
    // walls 10 cm up (Over Drive also 10 cm over its floor)
    for (int pass = 0; pass < (wave->index ? 2 : 1); ++pass) {
        const float probe = pass == 0 ? kWallProbe : lift + kWallProbe;
        const float from[3] = {position[0], position[1] + probe, position[2]};
        const float to[3] = {next[0], next[1] + probe, next[2]};
        float wall_hit[3];
        if (api->players->line_cast(from, to, kWallFilter, wall_hit)) {
            const float at_wall[3] = {wall_hit[0], wall_hit[1] - probe, wall_hit[2]};
            api->shells->set_pos(shell, at_wall);
            finish(shell, wave);
            return;
        }
    }
    if (wave->grounded) {   // along the floor at a constant speed; off a ledge it goes on straight and looks again
        const float next_base[3] = {next[0], next[1] + lift, next[2]};
        float floor_hit[3];
        if (ground_at(next_base, step, floor_hit)) {
            const float base[3] = {position[0], position[1] + lift, position[2]};
            const float along[3] = {floor_hit[0] - base[0], floor_hit[1] - base[1], floor_hit[2] - base[2]};
            const float along_length = length3(along);
            if (along_length > 0.0f) {
                float next_floor[3];
                for (int axis = 0; axis < 3; ++axis) next_floor[axis] = base[axis] + along[axis] / along_length * step;
                float settled[3];
                if (ground_at(next_floor, step, settled)) for (int axis = 0; axis < 3; ++axis) next_floor[axis] = settled[axis];
                next[0] = next_floor[0]; next[1] = next_floor[1] - lift; next[2] = next_floor[2];
            }
        }
    } else if (wave->vel[1] <= 0.0f) {   // Over Drive's waves land on what they reach, going level or down: the cast runs
        // kHeight under the wave, from the floor itself at the throw, so a wave thrown up at a launched enemy "landed" on its
        // first tick and slid along the floor under it (the user, 2026-12-12: launch, Trick Down, Drive: "still not tracking")
        const float from[3] = {position[0], position[1] + lift, position[2]};
        const float to[3] = {next[0], next[1] + lift, next[2]};
        float land_hit[3];
        if (api->players->line_cast(from, to, kLandFilter, land_hit)) {
            wave->grounded = 1;
            next[0] = land_hit[0]; next[1] = land_hit[1] - lift; next[2] = land_hit[2];
        }
    }
    api->shells->set_pos(shell, next);
    rearm(shell, wave, dt);
}

void drive_hit(dmc4_shell, void* shell_fields, const dmc4_shell_hit*) { static_cast<DriveFields*>(shell_fields)->hit = 1; }

// uPlVergilShell_Drive::setup: from his feet (Over Drive 75 cm up), aimed at a lock-on target within 5 degrees of his
// facing, at or above his feet and at most 60 degrees up (isTarget; SE also takes the nearest such target without a
// lock-on: not here), else straight ahead (Over Drive's first wave 5 degrees up); the second wave reuses the first's aim
// (uPlVergilShell_Drive::mOldVel: this Vergil's od_first_dir)
void spawn_wave(void* player, VergilFields* fields, int level, int index) {
    if (g_drive_cls < 0) return;
    const float* player_pos = unit_pos(player);
    const float start[3] = {player_pos[0], player_pos[1] + (index ? kHeight : 0.0f), player_pos[2]};
    const float yaw = at<float>(player, pf::kRotNow);
    const float forward_x = std::sin(yaw), forward_z = std::cos(yaw);
    float lock_point[3];
    // ours: with lock-on held, the fast waves (1, 2) go for the held target wherever it is, read without picking one (API
    // 19), each aimed at it when thrown and following it (track); the ground wave (0) keeps SE's cone
    const bool follow = index != 0 && lock_held(player);
    void* target = follow ? api->players->lockon_current(player, lock_point) : api->players->lockon_target(player, lock_point);
    bool aim = false;
    if (follow && target && alive_enemy(target)) {
        aim = true;
    } else if (target && alive_enemy(target) && lock_point[1] >= player_pos[1]) {
        const float flat_distance = dist_xz(player_pos, lock_point);
        if (flat_distance > 1.0f) {
            const float to_x = lock_point[0] - player_pos[0], to_z = lock_point[2] - player_pos[2];
            const float cos_yaw = (to_x * forward_x + to_z * forward_z) / flat_distance;
            const float rise = std::atan2(lock_point[1] - player_pos[1], flat_distance);
            aim = cos_yaw >= kAimCone && rise <= kAimMaxRise;
        }
    }
    float direction[3];
    if (index == 2 && !(follow && aim)) {
        for (int axis = 0; axis < 3; ++axis) direction[axis] = fields->od_first_dir[axis];
    } else if (index == 0) {
        if (aim) { direction[0] = lock_point[0] - player_pos[0]; direction[1] = 0.0f; direction[2] = lock_point[2] - player_pos[2]; }
        else { direction[0] = forward_x; direction[1] = 0.0f; direction[2] = forward_z; }
    } else {
        if (aim) { for (int axis = 0; axis < 3; ++axis) direction[axis] = lock_point[axis] - start[axis]; }
        else { direction[0] = forward_x * kOdUpCos; direction[1] = kOdUpSin; direction[2] = forward_z * kOdUpCos; }
    }
    float direction_length = length3(direction);
    // the target right at the start (or no first wave's direction kept)
    if (direction_length < 1e-4f) { direction[0] = forward_x; direction[1] = 0.0f; direction[2] = forward_z; direction_length = 1.0f; }
    for (float& component : direction) component /= direction_length;
    if (index == 1) for (int axis = 0; axis < 3; ++axis) fields->od_first_dir[axis] = direction[axis];
    const dmc4_shell shell = api->shells->spawn(g_drive_cls, player, start, std::atan2(direction[0], direction[2]));
    if (!shell) return;
    auto* wave = static_cast<DriveFields*>(api->shells->fields(shell));
    for (int axis = 0; axis < 3; ++axis) wave->vel[axis] = direction[axis];
    wave->index = (uint8_t)index;
    wave->lv = (uint8_t)level;
    wave->grounded = index == 0 ? 1 : 0;
    wave->speed = index == 0 ? kDriveSpeed : kOdSpeed;
    wave->max_time = (index == 0 ? kDriveDist[level] : kOdDist) / wave->speed;
    wave->col_frame = index == 0 ? kDriveCol : kOdCol;
    wave->roll = index == 1 ? kOdRoll : index == 2 ? -kOdRoll : 0.0f;
    orient(shell, direction, wave->roll);
    wave->target = follow && aim ? target : nullptr;
    if (wave->target) {
        // the lock-on point's height over the enemy only: the point can lag the enemy (a frame after a warp it held the old
        // place, and a wave kept steering for that spot, 3 m off)
        wave->target_offset[0] = 0.0f;
        wave->target_offset[1] = lock_point[1] - unit_pos(target)[1];
        wave->target_offset[2] = 0.0f;
    }
    wave->col_timer = wave->col_frame;   // its first group now
    rearm(shell, wave, 0.0f);
    shell_fx(shell, index == 0 ? kFxIndexDriveWave : kFxIndexOdWave, true);
}

void drive_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:   // setBasicLandAction(1081), the flip cancel, level 0
        snap(player);
        play(player, 0x439, 4, 3.0f);
        se_turn(player);
        open_cancels(player);
        at<uint8_t>(player, pf::kFlipCancel) = 1;   // mIsFlipCancel
        fields->drive_level = 0;
        fields->timer0 = 0.0f;
        ++phase;
        break;
    case 1:   // the wind-up's end: the charge loop
        if (motion_end(player)) {
            play(player, 0x43A, 0, 0.0f);
            fields->timer0 = 0.0f;
            play_loop_sound(player, kBankStyle, kSoundChargeLoop, force_edge_model(player));
            ++phase;
        }
        break;
    case 2:
        fields->timer0 += delta(player);
        if (fields->drive_level == 0 && fields->timer0 >= kChargeLv2) {
            fields->drive_level = 1;
            play_sound(player, kBankStyle, kSoundChargeLevel, force_edge_model(player));
        } else if (fields->drive_level == 1 && fields->timer0 >= kChargeLv3) {
            fields->drive_level = 2;
            play_sound(player, kBankStyle, kSoundChargeLevel, force_edge_model(player));
            break;   // SE: the release isn't looked at on the tick the level goes to 2
        }
        if (!melee_held(player) || fields->timer0 >= kChargeMax) {
            play(player, 0x43B, 0, 0.0f);
            stop_loop_sound(player, kBankStyle, kSoundChargeLoop);
            ++phase;
        }
        break;
    case 3:   // the release: the wave at free0 (frame 20), then phase 4
        if (window_crossed(player, fields, kSeFree0)) {
            spawn_wave(player, fields, fields->drive_level, 0);
            phase = 4;
        }
        [[fallthrough]];
    case 4:
        if (motion_end(player)) {
            api->players->set_action_footwork(player, 10.0f, 1);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

void over_drive_tick(void* player, uint32_t) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    int& phase = at<int>(player, pf::kPhase);
    begin_tick(player, fields);
    se_speed(player, fields);
    switch (phase) {
    case 0:   // setBasicLandAction(1085)
        snap(player);
        play(player, 0x43D, 4, 3.0f);
        se_turn(player);
        open_cancels(player);
        clear_speed(player);
        fields->drive_level = 0;   // no wave sent
        ++phase;
        break;
    case 1:
        if (!(fields->drive_level & kOdWave1Sent) && window_crossed(player, fields, kSeFree0)) {   // frame 24: the first wave
            spawn_wave(player, fields, 0, 1);
            fields->drive_level |= kOdWave1Sent;
        }
        if (!(fields->drive_level & kOdWave2Sent) && window_crossed(player, fields, kSeFree1)) {   // frame 46: the second
            spawn_wave(player, fields, 0, 2);
            fields->drive_level |= kOdWave2Sent;
        }
        if (motion_end(player)) {
            api->players->set_action_footwork(player, 10.0f, 1);
            return;
        }
        break;
    }
    end_tick(player, fields);
}

} // namespace

// Force Edge in hand and not thrown (Round Trip)
static bool force_edge_ready(void* player, const VergilFields* fields) {
    return held_weapon(player) == wp::kForceEdge && !fields->rt_out;
}

// Over Drive can start here: Force Edge in hand, the sword not thrown, on the ground (not rising), not already in Drive /
// Over Drive (SE etc 14 and its row's ground attribute)
bool over_drive_possible(void* player, const VergilFields* fields) {
    if (!force_edge_ready(player, fields) || !landed(player)) return false;
    const uint32_t atck = at<uint32_t>(player, pf::kAtckId);
    return !(in_action(player, kActAttack) && (atck == fe::kIdDrive || atck == fe::kIdOverDrive));
}

namespace {

// melee pressed at most kChordTicks ago and still held: a style press then joins it as style + melee. A longer hold is a
// charge (Beowulf's, Round Trip's, a Judgement Cut's), and a trick out of a charge stays a trick (tester feedback via the
// user, 2026-12-15: "if I hold a move charge and Trick while I charge, it triggers said move"). Melee pressed while
// style is held (the game's own command 81, and the lock-off Drive spam tech) doesn't go through this
constexpr uint8_t kChordTicks = 8;
bool melee_fresh(void* player, const VergilFields* fields) {
    return melee_held(player) && fields->ds_hold > 0 && fields->ds_hold <= kChordTicks;
}

// style + melee (one pressed this tick, the other held: melee only freshly) in a grounded attack whose trick window
// (mMotCncl[C_GUN] mStat 2, the cancel gate on) is open, with `weapon` in hand: Over Drive (Force Edge) / Kick 13
// (Beowulf). Only Over Drive needs the sword not thrown (Kick 13 used to be refused while it was out)
bool trick_window_cancel(void* player, const VergilFields* fields, int weapon) {
    if (!in_action(player, kActAttack)) return false;
    if (weapon == wp::kForceEdge ? !over_drive_possible(player, fields) : held_weapon(player) != weapon) return false;
    const uint32_t atck = at<uint32_t>(player, pf::kAtckId);
    // Over Drive doesn't cancel itself (SE etc 14); Kick 13 does (the user, 2026-12-05: spamming it "just buffers another
    // one after it instead of cancelling into it"; its trick window opens at frame 5)
    if (atck == fe::kIdOverDrive || atck == fe::kIdDrive) return false;
    // Rapid Slash (28 / DT 29, its MoveDef dashes and ends 0x82-0x85) at any point, its dash too (the user, 2026-12-05:
    // "cancelling in the middle of rapid slash"; every window is shut there)
    if (!cb::is_rapid_slash(atck) && (!at<uint8_t>(player, pf::kCancelGate) || at<int>(player, kMotCnclGunStat) != 2)) return false;
    const bool input = (pressed(player, kBtnStyle) && melee_fresh(player, fields)) ||
                       (pressed(player, kBtnMelee) && style_held(player));
    return input && landed(player);
}

// ours (the user, 2026-12-05: Drive "finicky" when style comes first): style alone is Trick Up at once, which sets the
// air status on its first tick but rises only at its free0 (frame 9); melee in that wind-up gave a Helm Breaker from
// the floor and never Over Drive. Now melee there with style still held cancels it into Over Drive (Trick Up refunded),
// or with Beowulf into Kick 13 (the same input, V5.3). No ground test here: Trick Up's air status is already on
bool trick_up_push(void* player, VergilFields* fields) {
    if (!in_action(player, trick::kActTrickUp) || at<int>(player, pf::kPhase) != 1) return false;
    if (!pressed(player, kBtnMelee) || !style_held(player)) return false;
    const bool beowulf = held_weapon(player) == wp::kBeowulf;
    if (!beowulf && !force_edge_ready(player, fields)) return false;
    if (fields->trick_up_count) --fields->trick_up_count;
    set_land_stat(player, true);
    if (beowulf) start_attack(player, bw::kIdKick13, &kick13_tick);
    else start_attack(player, fe::kIdOverDrive, &over_drive_tick);
    return true;
}

// ours (the user, 2026-12-05: "can't cancel from rapid slash or any grounded yamato moves to drive"): Over Drive also
// cancels a grounded attack wherever the trick window (C_GUN) is open, not only where its own (C_COMMAND) is: style
// is part of its input, and SE's lock-off Drive tech already cancels through the trick press. Rapid Slash's end keeps
// C_COMMAND and C_JUMP shut until frame ~108 but the trick open from its start. Style + melee in either order. Kick 13
// gets what Over Drive gets (the user, 2026-12-05)
bool trick_window_push(void* player, VergilFields* fields) {
    if (trick_window_cancel(player, fields, wp::kForceEdge)) {
        start_attack(player, fe::kIdOverDrive, &over_drive_tick);
        return true;
    }
    if (trick_window_cancel(player, fields, wp::kBeowulf)) {
        start_attack(player, bw::kIdKick13, &kick13_tick);
        return true;
    }
    return false;
}

// SE's same-time push (resetSameTimePushTimer 0x4DB880 / updateSameTimePushTimer 0x4DDAC0): Force Edge's A combo hits
// (53-55) and B combo's first (56) open a 2-tick window as they start; style pressed in it with melee still held, on the
// ground with Force Edge in hand, turns the move into Over Drive at once. So melee a moment before style still gives
// Over Drive, where command 81 alone needs style held first (the user, 2026-12-05: Drive "finicky to land" without it).
// Beowulf's Left Straight, Right Body, Whirlwind and Straight push into Kick 13 (from their P1). The Yamato's push (A
// combo hits 1-4 -> Judgement Cut End 31, jce.cpp; SE: setBasicLandAction) needs no DT / Concentration here (SE: etc 18;
// the user 2026-12-06, for testing). Not ported: the air trick's window.
void se_same_time_push(void* player, VergilFields* fields) {
    const uint32_t atck = in_action(player, kActAttack) ? at<uint32_t>(player, pf::kAtckId) : 0;
    const bool beowulf_push = atck == bw::kIdLeftStraight || atck == bw::kIdRightBody || atck == bw::kIdWhirlwind ||
                              atck == bw::kIdStraight;
    const bool yamato_push = atck >= kIdYamatoComboFirst && atck <= kIdYamatoComboLast;
    const bool force_edge_push = atck >= fe::kIdComboA1 && atck <= fe::kIdComboB1;
    if (!force_edge_push && !beowulf_push && !yamato_push) {
        fields->push_atck = 0;
        fields->push_timer = 0.0f;
        return;
    }
    if (atck != fields->push_atck) {   // a new move: the window opens
        fields->push_atck = atck;
        fields->push_timer = kPushWindow;
    }
    if (fields->push_timer <= 0.0f) return;
    if (melee_fresh(player, fields) && pressed(player, kBtnStyle) && landed(player)) {
        if (yamato_push && held_weapon(player) == wp::kYamato) {
            fields->push_timer = 0.0f;
            set_land_stat(player, true);
            start_attack(player, kIdJce, &jce_tick);
            return;
        }
        if (beowulf_push && held_weapon(player) == wp::kBeowulf) {
            fields->push_timer = 0.0f;
            start_attack(player, bw::kIdKick13, &kick13_tick);
            return;
        }
        // (a Yamato combo hit with Force Edge switched in pushes into Over Drive too, as before)
        if (!beowulf_push && over_drive_possible(player, fields)) {
            fields->push_timer = 0.0f;
            start_attack(player, fe::kIdOverDrive, &over_drive_tick);
            return;
        }
    }
    fields->push_timer -= delta(player);
}

} // namespace

// every tick: the ways into Over Drive / Kick 13 / Judgement Cut End besides the rows, in this order
void same_time_push(void* player, VergilFields* fields) {
    if (trick_up_push(player, fields)) return;
    if (trick_window_push(player, fields)) return;
    se_same_time_push(player, fields);
}

// Force Edge's charge effects on the sword, each tick (SE uPlayerVergil::updateRoundTripEffect 0x4EE5B0 /
// updateDriveEffect 0x4EE780): Round Trip's are roundtrip.cpp's round_trip_charge_fx_update; Drive's charge loop (75,
// phase 2): 0x49 (kFxDrive) at once, 0x4B at Drive_ChargeLv2 (60) and Lv3 (180); it fades when the loop ends. Drive's
// sounds are in drive_tick.
void fe_charge_fx_update(void* player, VergilFields* fields) {
    round_trip_charge_fx_update(player, fields);
    void* sword = force_edge_model(player);
    const bool charging = in_action(player, kActAttack) && at<uint32_t>(player, pf::kAtckId) == fe::kIdDrive &&
                          at<int>(player, pf::kPhase) == 2 && fields->timer0 > 0.0f && sword;
    if (!charging) {
        if (fields->drive_fx_phase > 0) player_fx_end(player, kFxDrive);
        fields->drive_fx_phase = 0;
        return;
    }
    if (fields->drive_fx_phase == 0) {
        model_fx(player, sword, kFxIndexDriveCharge, kFxDrive, 0xFFFFFFFFu);
        fields->drive_fx_phase = 1;
    } else if (fields->drive_fx_phase == 1 && fields->timer0 >= kChargeLv2) {
        model_fx(player, sword, kFxIndexDriveLevel, -1, 0xFFFFFFFFu);
        fields->drive_fx_phase = 2;
    } else if (fields->drive_fx_phase == 2 && fields->timer0 >= kChargeLv3) {
        model_fx(player, sword, kFxIndexDriveLevel, -1, 0xFFFFFFFFu);
        fields->drive_fx_phase = 3;
    }
}

void register_drive() {
    for (const auto& row : kRows) api->players->add_move_row(self, character, row);
    api->players->add_move(self, character, fe::kIdDrive, &drive_tick);
    api->players->add_move(self, character, fe::kIdOverDrive, &over_drive_tick);
    if (api->shells) {
        dmc4_shell_class shell_class = {};
        shell_class.size = sizeof shell_class;
        shell_class.name = "DriveWave";
        shell_class.fields_size = sizeof(DriveFields);
        shell_class.update = drive_update;
        shell_class.hit = drive_hit;
        g_drive_cls = api->shells->register_class(self, &shell_class);
    }
}
