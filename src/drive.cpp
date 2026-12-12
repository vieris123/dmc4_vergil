// drive.cpp: Force Edge's Drive and Over Drive (V5.2; SE moveAtck_FE_Drive 0x4DA840 / _OverDrive 0x4DA7A0, the shell
// uPlVergilShell_Drive create 0x50E990 / setup 0x50F9E0 / update 0x50EC50; the brief in Vibed/Vergil/v5_weapons.md).
// Over Drive (76): style held + melee (command 81): two fast crossed waves (rolled +-30 degrees, 95 cm a tick, 9 m: SE's
// 6 m x 1.5, ours), 75 cm up, aimed at the lock-on target (else 5 degrees up), each stopping at its first hit (lingering 6
// ticks); with lock-on held they go for the held target wherever it is and turn toward it in flight (ours). Drive (75):
// melee during Over Drive's C_NORM0 window: a wind-up, then a charge while melee is held (level 1 at 60 ticks, 2 at 180,
// released at 600), then a ground wave (8 cm a tick; 840 / 1350 / 2250 cm by level, SE's x 3) that follows the floor and goes through
// enemies, hitting each again every 10 ticks. Concentration-scaled values at level 2.
// SE's same-time push into Over Drive (style pressed with melee held as Force Edge's A / B combo starts) is same_time_push.
// Not ported: the boss distances, the hidden 0x10000000 ground query (the charge effects on the weapon are
// fe_charge_fx_update below).
#include "vergil.hpp"

#include <cmath>

namespace {

constexpr uint32_t kIdDrive = 75, kIdOverDrive = 76;
constexpr float kTurn = 0.41887903f;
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
constexpr int kDriveGroup = 13, kOdGroup = 12, kDriveAtk = 20, kOdAtk1 = 23, kOdAtk2 = 26;   // pl030Shl
constexpr int kFxDrive = 0x52, kFxOd = 0x4A, kFxDriveEnd = 0x54, kFxOdEnd1 = 0x53, kFxOdEnd2 = 0x57;
// sounds (style bank). SE moveAtck_FE_Drive 0x4DA840: the charge loop (msse 103 Drivetameloop) on the sword as the charge
// motion 1082 starts, a chime there at each level, the loop stopped on the release (1083). SE uPlVergilShell_Drive::setEfct
// 0x50F300 (the wave's end effect): 0xA5 where the ground wave ends, 0xA4 where an Over Drive wave ends
constexpr int kSoundChargeLoop = 0x65, kSoundChargeLevel = 0x4F, kSoundDriveEnd = 0xA5, kSoundOverDriveEnd = 0xA4;

const uint32_t kRows[2][14] = {
    // Over Drive: COMMAND 81 (style held + melee), etc 14 (sword not thrown, not in Over Drive), ground, C_COMMAND
    {2, kIdOverDrive, 7, 1, 0x51, 0xC, 0xFFFFFFFF, 0xE, 1, 0x03000001, 0, 0, 0, 0},
    // Drive: melee, cancel only: C_NORM0 open and the attack is Over Drive (76)
    {0, kIdDrive, 2, 0, 0, 0xC, 0xFFFFFFFF, 0xD, 1, 0x00000001, 0x4C000002, 0, 0, 0},
};

int g_drive_cls = -1;
float g_od_dir[3] = {0.0f, 0.0f, 1.0f};   // the first wave's direction, for the second (uPlVergilShell_Drive::mOldVel)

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

float len3(const float* v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// the shell turned so +z runs along fwd (+y up), then rolled about it (setOrientationZY, then the waves' +-30 degrees)
void orient(dmc4_shell s, const float* fwd, float roll) {
    float z[3] = {fwd[0], fwd[1], fwd[2]};
    const float zl = len3(z);
    for (float& c : z) c /= zl;
    float x[3] = {z[2], 0.0f, -z[0]};   // up x z
    float xl = len3(x);
    if (xl < 1e-4f) { x[0] = 1.0f; x[1] = x[2] = 0.0f; xl = 1.0f; }
    for (float& c : x) c /= xl;
    float y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
    if (roll != 0.0f) {
        const float c = std::cos(roll), sn = std::sin(roll);
        float x2[3], y2[3];
        for (int k = 0; k < 3; ++k) { x2[k] = x[k] * c + y[k] * sn; y2[k] = -x[k] * sn + y[k] * c; }
        for (int k = 0; k < 3; ++k) { x[k] = x2[k]; y[k] = y2[k]; }
    }
    // the rotation with columns x, y, z as a quaternion (x y z w)
    const float m00 = x[0], m10 = x[1], m20 = x[2], m01 = y[0], m11 = y[1], m21 = y[2], m02 = z[0], m12 = z[1], m22 = z[2];
    float q[4];
    const float tr = m00 + m11 + m22;
    if (tr > 0.0f) {
        const float t = std::sqrt(tr + 1.0f) * 2.0f;
        q[3] = 0.25f * t; q[0] = (m21 - m12) / t; q[1] = (m02 - m20) / t; q[2] = (m10 - m01) / t;
    } else if (m00 > m11 && m00 > m22) {
        const float t = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q[3] = (m21 - m12) / t; q[0] = 0.25f * t; q[1] = (m01 + m10) / t; q[2] = (m02 + m20) / t;
    } else if (m11 > m22) {
        const float t = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q[3] = (m02 - m20) / t; q[0] = (m01 + m10) / t; q[1] = 0.25f * t; q[2] = (m12 + m21) / t;
    } else {
        const float t = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q[3] = (m10 - m01) / t; q[0] = (m02 + m20) / t; q[1] = (m12 + m21) / t; q[2] = 0.25f * t;
    }
    api->shells->set_rot(s, q);
}

// getGroundTri: a ray down through p from +step to -step (filter 0x20200); true = floor found more than 0.01 away
bool ground_at(const float* p, float step, float* hit) {
    const float a[3] = {p[0], p[1] + step, p[2]}, b[3] = {p[0], p[1] - step, p[2]};
    if (!api->players->line_cast(a, b, 0x20200, hit)) return false;
    const float d[3] = {hit[0] - a[0], hit[1] - a[1], hit[2] - a[2]};
    return len3(d) > 0.01f;
}

// setEfct: its end effect; Drive goes now, Over Drive's waves linger 6 ticks (still hitting)
void finish(dmc4_shell s, DriveFields* x) {
    if (x->ending) return;
    x->ending = 1;
    shell_fx(s, x->index == 0 ? kFxDriveEnd : x->index == 1 ? kFxOdEnd1 : kFxOdEnd2, false);
    float wave_pos[3];
    void* owner = api->shells->owner(s);
    if (owner && api->shells->get_pos(s, wave_pos))
        play_sound(owner, kBankStyle, x->index == 0 ? kSoundDriveEnd : kSoundOverDriveEnd, nullptr, -1, wave_pos);
    if (x->index == 0) api->shells->end(s);
    else x->rest = kOdRest;
}

void rearm(dmc4_shell s, DriveFields* x, float dt) {
    x->col_timer += dt;
    if (x->col_timer < x->col_frame) return;
    x->col_timer -= x->col_frame;
    const int group = x->index == 0 ? kDriveGroup : kOdGroup;
    const int atk = x->index == 0 ? kDriveAtk + x->lv : x->index == 1 ? kOdAtk1 : kOdAtk2;
    api->shells->set_collision(s, group, atk, x->col_frame, 1);
}

// A fast wave turns toward its target's lock-on point, kTrackTurn at most a tick (level only once it follows the floor)
void track(dmc4_shell shell, DriveFields* fields, const float* wave_pos) {
    if (!alive_enemy(fields->target)) { fields->target = nullptr; return; }
    const float* enemy_pos = reinterpret_cast<const float*>(static_cast<char*>(fields->target) + 0x30);
    float wanted[3];
    for (int axis = 0; axis < 3; ++axis) wanted[axis] = enemy_pos[axis] + fields->target_offset[axis] - wave_pos[axis];
    if (fields->grounded) wanted[1] = 0.0f;
    const float distance = len3(wanted);
    if (distance < kTrackReach) { fields->target = nullptr; return; }
    for (float& component : wanted) component /= distance;
    float heading[3] = {fields->vel[0], fields->vel[1], fields->vel[2]};
    if (fields->grounded) {
        heading[1] = 0.0f;
        const float heading_length = len3(heading);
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
        const float new_length = len3(fields->vel);
        for (float& component : fields->vel) component /= new_length;
    }
    orient(shell, fields->vel, fields->roll);
}

void drive_update(dmc4_shell s, void* fields, float dt) {
    auto* x = static_cast<DriveFields*>(fields);
    if (x->ending) {
        rearm(s, x, dt);
        x->rest -= dt;
        if (x->rest <= 0.0f) api->shells->end(s);
        return;
    }
    if (x->hit && x->index != 0) { finish(s, x); return; }   // Over Drive's waves stop at their first hit
    x->timer += dt;
    if (x->timer > x->max_time) { finish(s, x); return; }
    float p[3];
    if (!api->shells->get_pos(s, p)) return;
    if (x->target) track(s, x, p);
    const float step = x->speed * dt;
    float n[3] = {p[0] + x->vel[0] * step, p[1] + x->vel[1] * step, p[2] + x->vel[2] * step};
    const float lift = x->index ? -kHeight : 0.0f;   // the floor under the wave
    // walls 10 cm up (Over Drive also 10 cm over its floor)
    for (int pass = 0; pass < (x->index ? 2 : 1); ++pass) {
        const float up = pass == 0 ? 10.0f : lift + 10.0f;
        const float a[3] = {p[0], p[1] + up, p[2]}, b[3] = {n[0], n[1] + up, n[2]};
        float hit[3];
        if (api->players->line_cast(a, b, 0x40000, hit)) {
            const float at_wall[3] = {hit[0], hit[1] - up, hit[2]};
            api->shells->set_pos(s, at_wall);
            finish(s, x);
            return;
        }
    }
    if (x->grounded) {   // along the floor at a constant speed; off a ledge it goes on straight and looks again
        const float base[3] = {n[0], n[1] + lift, n[2]};
        float g[3];
        if (ground_at(base, step, g)) {
            const float pb[3] = {p[0], p[1] + lift, p[2]};
            float d[3] = {g[0] - pb[0], g[1] - pb[1], g[2] - pb[2]};
            const float dl = len3(d);
            if (dl > 0.0f) {
                float nb[3] = {pb[0] + d[0] / dl * step, pb[1] + d[1] / dl * step, pb[2] + d[2] / dl * step};
                float g2[3];
                if (ground_at(nb, step, g2)) for (int k = 0; k < 3; ++k) nb[k] = g2[k];
                n[0] = nb[0]; n[1] = nb[1] - lift; n[2] = nb[2];
            }
        }
    } else if (x->vel[1] <= 0.0f) {   // Over Drive's waves land on what they reach, going level or down: the cast runs
        // kHeight under the wave, from the floor itself at the throw, so a wave thrown up at a launched enemy "landed" on its
        // first tick and slid along the floor under it (the user, 2026-12-12: launch, Trick Down, Drive: "still not tracking")
        const float a[3] = {p[0], p[1] + lift, p[2]}, b[3] = {n[0], n[1] + lift, n[2]};
        float hit[3];
        if (api->players->line_cast(a, b, 0x7F00, hit)) {
            x->grounded = 1;
            n[0] = hit[0]; n[1] = hit[1] - lift; n[2] = hit[2];
        }
    }
    api->shells->set_pos(s, n);
    rearm(s, x, dt);
}

void drive_hit(dmc4_shell, void* fields, const dmc4_shell_hit*) { static_cast<DriveFields*>(fields)->hit = 1; }

// uPlVergilShell_Drive::setup: from his feet (Over Drive 75 cm up), aimed at a lock-on target within 5 degrees of his
// facing, at or above his feet and at most 60 degrees up (isTarget; SE also takes the nearest such target without a
// lock-on: not here), else straight ahead (Over Drive's first wave 5 degrees up); the second wave reuses the first's aim
void spawn_wave(void* pl, int lv, int index) {
    if (g_drive_cls < 0) return;
    const float* p = &at<float>(pl, pf::kPos);
    const float start[3] = {p[0], p[1] + (index ? kHeight : 0.0f), p[2]};
    const float yaw = at<float>(pl, pf::kRotNow);
    const float fx = std::sin(yaw), fz = std::cos(yaw);
    float tp[3];
    // ours: with lock-on held, the fast waves (1, 2) go for the held target wherever it is, read without picking one (API
    // 19), each aimed at it when thrown and following it (track); the ground wave (0) keeps SE's cone
    const bool locked = (at<uint32_t>(pl, pf::kBtnOn) & 0x10) != 0;
    const bool follow = index != 0 && locked && api->version >= 19;
    void* t = follow ? api->players->lockon_current(pl, tp) : api->players->lockon_target(pl, tp);
    bool aim = false;
    if (follow && t && alive_enemy(t)) {
        aim = true;
    } else if (t && alive_enemy(t) && tp[1] >= p[1]) {
        const float dx = tp[0] - p[0], dz = tp[2] - p[2], h = std::sqrt(dx * dx + dz * dz);
        if (h > 1.0f) {
            const float cos_yaw = (dx * fx + dz * fz) / h;
            const float rise = std::atan2(tp[1] - p[1], h);
            aim = cos_yaw >= 0.99619f && rise <= 1.0471976f;
        }
    }
    float v[3];
    if (index == 2 && !(follow && aim)) {
        for (int k = 0; k < 3; ++k) v[k] = g_od_dir[k];
    } else if (index == 0) {
        if (aim) { v[0] = tp[0] - p[0]; v[1] = 0.0f; v[2] = tp[2] - p[2]; }
        else { v[0] = fx; v[1] = 0.0f; v[2] = fz; }
    } else {
        if (aim) { for (int k = 0; k < 3; ++k) v[k] = tp[k] - start[k]; }
        else { const float c5 = 0.9961947f, s5 = 0.0871557f; v[0] = fx * c5; v[1] = s5; v[2] = fz * c5; }
    }
    float vl = len3(v);
    if (vl < 1e-4f) { v[0] = fx; v[1] = 0.0f; v[2] = fz; vl = 1.0f; }   // the target right at the start
    for (float& c : v) c /= vl;
    if (index == 1) for (int k = 0; k < 3; ++k) g_od_dir[k] = v[k];
    const dmc4_shell s = api->shells->spawn(g_drive_cls, pl, start, std::atan2(v[0], v[2]));
    if (!s) return;
    auto* x = static_cast<DriveFields*>(api->shells->fields(s));
    for (int k = 0; k < 3; ++k) x->vel[k] = v[k];
    x->index = (uint8_t)index;
    x->lv = (uint8_t)lv;
    x->grounded = index == 0 ? 1 : 0;
    x->speed = index == 0 ? kDriveSpeed : kOdSpeed;
    x->max_time = (index == 0 ? kDriveDist[lv] : kOdDist) / x->speed;
    x->col_frame = index == 0 ? kDriveCol : kOdCol;
    x->roll = index == 1 ? 0.5235988f : index == 2 ? -0.5235988f : 0.0f;
    orient(s, v, x->roll);
    x->target = follow && aim ? t : nullptr;
    if (x->target) {
        const float* enemy_pos = reinterpret_cast<const float*>(static_cast<char*>(t) + 0x30);
        // the lock-on point's height over the enemy only: the point can lag the enemy (a frame after a warp it held the old
        // place, and a wave kept steering for that spot, 3 m off)
        x->target_offset[0] = 0.0f;
        x->target_offset[1] = tp[1] - enemy_pos[1];
        x->target_offset[2] = 0.0f;
    }
    x->col_timer = x->col_frame;   // its first group now
    rearm(s, x, 0.0f);
    shell_fx(s, index == 0 ? kFxDrive : kFxOd, true);
}

bool melee_held(void* pl) { return (at<uint32_t>(pl, pf::kBtnOn) & 1) != 0; }

void drive_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:   // setBasicLandAction(1081), the flip cancel, level 0
        snap(pl);
        api->players->set_motion(pl, 0x439, 4, 3.0f, 0.0f, 1.0f);
        se_turn(pl, kTurn);
        open_cancels(pl);
        at<uint8_t>(pl, 0x20C8) = 1;   // mIsFlipCancel
        f->fe_tier = 0;                // the Drive's level
        f->fe_flag0 = 0;
        f->timer0 = 0.0f;
        ++phase;
        break;
    case 1:   // the wind-up's end: the charge loop
        if (motion_end(pl)) {
            api->players->set_motion(pl, 0x43A, 0, 0.0f, 0.0f, 1.0f);
            f->timer0 = 0.0f;
            play_loop_sound(pl, kBankStyle, kSoundChargeLoop, force_edge_model(pl));
            ++phase;
        }
        break;
    case 2:
        f->timer0 += delta(pl);
        if (f->fe_tier == 0 && f->timer0 >= kChargeLv2) {
            f->fe_tier = 1;
            play_sound(pl, kBankStyle, kSoundChargeLevel, force_edge_model(pl));
        } else if (f->fe_tier == 1 && f->timer0 >= kChargeLv3) {
            f->fe_tier = 2;
            play_sound(pl, kBankStyle, kSoundChargeLevel, force_edge_model(pl));
            break;   // SE: the release isn't looked at on the tick the level goes to 2
        }
        if (!melee_held(pl) || f->timer0 >= kChargeMax) {
            api->players->set_motion(pl, 0x43B, 0, 0.0f, 0.0f, 1.0f);
            stop_loop_sound(pl, kBankStyle, kSoundChargeLoop);
            ++phase;
        }
        break;
    case 3:
        if (!f->fe_flag0 && se_free(pl, f, 0x12)) {   // frame 20: the wave
            spawn_wave(pl, f->fe_tier, 0);
            f->fe_flag0 = 1;
        }
        if (motion_end(pl)) {
            api->players->set_action_footwork(pl, 10.0f, 1);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

void over_drive_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:   // setBasicLandAction(1085)
        snap(pl);
        api->players->set_motion(pl, 0x43D, 4, 3.0f, 0.0f, 1.0f);
        se_turn(pl, kTurn);
        open_cancels(pl);
        clear_speed(pl);
        f->fe_flag0 = 0;
        ++phase;
        break;
    case 1:
        if (!(f->fe_flag0 & 1) && se_free(pl, f, 0x12)) {   // frame 24: the first wave
            spawn_wave(pl, 0, 1);
            f->fe_flag0 |= 1;
        }
        if (!(f->fe_flag0 & 2) && se_free(pl, f, 0x13)) {   // frame 46: the second
            spawn_wave(pl, 0, 2);
            f->fe_flag0 |= 2;
        }
        if (motion_end(pl)) {
            api->players->set_action_footwork(pl, 10.0f, 1);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

} // namespace

// style + melee (one pressed this tick, the other held) in a grounded attack whose trick window (mMotCncl[C_GUN] mStat
// 2, the cancel gate on) is open, with `weapon` in hand: Over Drive (Force Edge) / Kick 13 (Beowulf)
bool trick_window_cancel(void* pl, VergilFields* f, int weapon) {
    if (at<int>(pl, pf::kAction) != 12 || held_weapon(pl) != weapon || f->rt_out) return false;
    const uint32_t atck = at<uint32_t>(pl, pf::kAtckId);
    // Over Drive doesn't cancel itself (SE etc 14); Kick 13 does (the user, 2026-12-05: spamming it "just buffers another
    // one after it instead of cancelling into it"; its trick window opens at frame 5)
    if (atck == kIdOverDrive || atck == kIdDrive) return false;
    // Rapid Slash (28 / DT 29, its MoveDef dashes and ends 0x82-0x85) at any point, its dash too (the user, 2026-12-05:
    // "cancelling in the middle of rapid slash"; every window is shut there)
    const bool rapid = atck == 28 || atck == 29 || (atck >= 0x82 && atck <= 0x85);
    if (!rapid && (!at<uint8_t>(pl, pf::kCancelGate) || at<int>(pl, 0x30C0 + 6 * 0x2C + 4) != 2)) return false;
    const uint32_t on = at<uint32_t>(pl, pf::kBtnOn), trg = at<uint32_t>(pl, pf::kBtnTrg);
    const bool input = ((trg & 0x200) && (on & 1)) || ((trg & 1) && (on & 0x200));
    return input && at<float>(pl, pf::kVelY) <= 0.0f && api->players->is_land(pl);
}

// SE's same-time push (resetSameTimePushTimer 0x4DB880 / updateSameTimePushTimer 0x4DDAC0): Force Edge's A combo hits
// (53-55) and B combo's first (56) open a 2-tick window as they start; style pressed in it with melee still held, on the
// ground with Force Edge in hand, turns the move into Over Drive at once. So melee a moment before style still gives
// Over Drive, where command 81 alone needs style held first (the user, 2026-12-05: Drive "finicky to land" without it).
// The Yamato's push (A combo hits 1-4 -> Judgement Cut End 31, jce.cpp) needs no DT / Concentration here (SE: etc 18;
// the user 2026-12-06, for testing). Not ported: the air trick's window.
void same_time_push(void* pl, VergilFields* f) {
    // ours (the user, 2026-12-05: Drive "finicky" when style comes first): style alone is Trick Up at once, which sets the
    // air status on its first tick but rises only at its free0 (frame 9); melee in that wind-up gave a Helm Breaker from
    // the floor and never Over Drive. Now melee there with style still held cancels it into Over Drive (Trick Up refunded)
    if (at<int>(pl, pf::kAction) == trick::kActTrickUp && at<int>(pl, pf::kPhase) == 1 &&
        (at<uint32_t>(pl, pf::kBtnTrg) & 1) && (at<uint32_t>(pl, pf::kBtnOn) & 0x200) &&
        ((held_weapon(pl) == wp::kForceEdge && !f->rt_out) || held_weapon(pl) == wp::kBeowulf)) {
        if (f->trick_up_count) --f->trick_up_count;
        set_land_stat(pl, true);
        if (held_weapon(pl) == wp::kBeowulf) {   // Kick 13: the same input as Over Drive (V5.3)
            api->players->set_action_atck(pl, bw::kIdKick13);
            kick13_tick(pl, bw::kIdKick13);
            return;
        }
        api->players->set_action_atck(pl, kIdOverDrive);
        over_drive_tick(pl, kIdOverDrive);
        return;
    }
    // ours (the user, 2026-12-05: "can't cancel from rapid slash or any grounded yamato moves to drive"): Over Drive also
    // cancels a grounded attack wherever the trick window (C_GUN) is open, not only where its own (C_COMMAND) is: style
    // is part of its input, and SE's lock-off Drive tech already cancels through the trick press. Rapid Slash's end keeps
    // C_COMMAND and C_JUMP shut until frame ~108 but the trick open from its start. Style + melee in either order
    if (trick_window_cancel(pl, f, wp::kForceEdge)) {
        api->players->set_action_atck(pl, kIdOverDrive);
        over_drive_tick(pl, kIdOverDrive);
        return;
    }
    if (trick_window_cancel(pl, f, wp::kBeowulf)) {   // Kick 13 gets what Over Drive gets (the user, 2026-12-05)
        api->players->set_action_atck(pl, bw::kIdKick13);
        kick13_tick(pl, bw::kIdKick13);
        return;
    }
    const uint32_t atck = at<int>(pl, pf::kAction) == 12 ? at<uint32_t>(pl, pf::kAtckId) : 0;
    // SE's pushes: Force Edge's A combo / B combo 0 -> Over Drive; Beowulf's Left Straight, Right Body, Whirlwind and
    // Straight -> Kick 13 (updateSameTimePushTimer from their P1)
    const bool bw_push = atck == bw::kIdLeftStraight || atck == bw::kIdRightBody || atck == bw::kIdWhirlwind ||
                         atck == bw::kIdStraight;
    const bool yamato_push = atck >= 1 && atck <= 4;   // the Yamato's A combo -> Judgement Cut End (SE: setBasicLandAction)
    const bool pushable = atck == 53 || atck == 54 || atck == 55 || atck == 56 || bw_push || yamato_push;
    if (!pushable) {
        f->push_atck = 0;
        f->push_timer = 0.0f;
        return;
    }
    if (atck != f->push_atck) {   // a new move: the window opens
        f->push_atck = atck;
        f->push_timer = 2.0f;
    }
    if (f->push_timer <= 0.0f) return;
    const bool melee = (at<uint32_t>(pl, pf::kBtnOn) & 1) != 0, style = (at<uint32_t>(pl, pf::kBtnTrg) & 0x200) != 0;
    if (melee && style && at<float>(pl, pf::kVelY) <= 0.0f && api->players->is_land(pl)) {
        if (yamato_push && held_weapon(pl) == wp::kYamato) {
            f->push_timer = 0.0f;
            set_land_stat(pl, true);
            api->players->set_action_atck(pl, kIdJce);
            jce_tick(pl, kIdJce);
            return;
        }
        if (bw_push && held_weapon(pl) == wp::kBeowulf) {
            f->push_timer = 0.0f;
            api->players->set_action_atck(pl, bw::kIdKick13);
            kick13_tick(pl, bw::kIdKick13);
            return;
        }
        if (!bw_push && held_weapon(pl) == wp::kForceEdge && !f->rt_out) {
            f->push_timer = 0.0f;
            api->players->set_action_atck(pl, kIdOverDrive);
            over_drive_tick(pl, kIdOverDrive);
            return;
        }
    }
    f->push_timer -= delta(pl);
}

// Force Edge's charge effects on the sword, each tick (SE uPlayerVergil::updateRoundTripEffect 0x4EE5B0 /
// updateDriveEffect 0x4EE780):
// - Round Trip's charge: melee held with Force Edge in hand (SE getCmdTameTime of command 30) for RountTrip_EffectFrame
//   (30) ticks: 0x4C on the sword (id 14); at the full hold (the command's, kHold 105 here): it fades, 0x55 and 0x4D (id
//   14). While the hold or Round Trip (63 / 64) is on; else they fade (killed when Force Edge isn't held). Ours: they
//   also end once the sword is thrown (our thrown sword is a shell, the attached model hidden).
// - Drive's charge loop (75, phase 2): 0x49 (id 16) at once, 0x4B at Drive_ChargeLv2 (60) and Lv3 (180); it fades
//   when the loop ends.
// Round Trip's charge sounds (style bank, on him; SE updateRoundTripEffect / resetRoundTripEffect 0x4EDF50): the charge
// loop 0x4C with the first glow, 0x4E at the full hold (the loop plays on), the loop stopped when the effects reset. Drive's
// are in drive_tick. Not ported: hiding the effects while he is see-through (setEffectTransId).
void fe_charge_fx_update(void* pl, VergilFields* f) {
    constexpr int kRtId = 14, kDriveId = 16;
    constexpr int kSoundRtChargeLoop = 0x4C, kSoundRtChargeFull = 0x4E;
    constexpr uint16_t kRtEffectFrame = 30, kRtFull = 105;
    const bool fe = held_weapon(pl) == wp::kForceEdge;
    f->fe_hold = fe && melee_held(pl) ? (uint16_t)(f->fe_hold < 0xFFFF ? f->fe_hold + 1 : 0xFFFF) : 0;
    void* sword = force_edge_model(pl);
    // Round Trip
    const uint32_t atck = at<int>(pl, pf::kAction) == 12 ? at<uint32_t>(pl, pf::kAtckId) : 0;
    const bool rt_on = fe && !f->rt_out && sword && (f->fe_hold > 0 || atck == 63 || atck == 64);
    if (!rt_on) {
        if (f->rt_fx_phase > 0) {
            if (fe) player_fx_end(pl, kRtId);
            else player_fx_kill(pl, kRtId);
            stop_loop_sound(pl, kBankStyle, kSoundRtChargeLoop);
        }
        f->rt_fx_phase = 0;
    } else if (f->rt_fx_phase == 0 && f->fe_hold >= kRtEffectFrame) {
        model_fx(pl, sword, 0x4C, kRtId);
        play_loop_sound(pl, kBankStyle, kSoundRtChargeLoop);
        f->rt_fx_phase = 1;
    } else if (f->rt_fx_phase == 1 && f->fe_hold >= kRtFull) {
        player_fx_end(pl, kRtId);
        model_fx(pl, sword, 0x55, -1);
        model_fx(pl, sword, 0x4D, kRtId);
        play_sound(pl, kBankStyle, kSoundRtChargeFull);
        f->rt_fx_phase = 2;
    }
    // Drive
    const bool drive_on = atck == kIdDrive && at<int>(pl, pf::kPhase) == 2 && f->timer0 > 0.0f && sword;
    if (!drive_on) {
        if (f->drive_fx_phase > 0) player_fx_end(pl, kDriveId);
        f->drive_fx_phase = 0;
        return;
    }
    if (f->drive_fx_phase == 0) {
        model_fx(pl, sword, 0x49, kDriveId, 0xFFFFFFFFu);
        f->drive_fx_phase = 1;
    } else if (f->drive_fx_phase == 1 && f->timer0 >= kChargeLv2) {
        model_fx(pl, sword, 0x4B, -1, 0xFFFFFFFFu);
        f->drive_fx_phase = 2;
    } else if (f->drive_fx_phase == 2 && f->timer0 >= kChargeLv3) {
        model_fx(pl, sword, 0x4B, -1, 0xFFFFFFFFu);
        f->drive_fx_phase = 3;
    }
}

void register_drive() {
    for (const auto& row : kRows) api->players->add_move_row(self, character, row);
    api->players->add_move(self, character, kIdDrive, &drive_tick);
    api->players->add_move(self, character, kIdOverDrive, &over_drive_tick);
    if (api->version >= 15 && api->shells) {
        dmc4_shell_class c = {};
        c.size = sizeof c;
        c.name = "DriveWave";
        c.fields_size = sizeof(DriveFields);
        c.update = drive_update;
        c.hit = drive_hit;
        g_drive_cls = api->shells->register_class(self, &c);
    }
}
