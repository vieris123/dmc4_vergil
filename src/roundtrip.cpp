// roundtrip.cpp: Force Edge's Round Trip (V5.2; SE moveAtck_FE_RoundTrip 0x4D9B50 / _RoundTripAir 0x4D9C20, the thrown
// sword uPlWpVergilForceEdge::setThrow 0x523A90 / update 0x524380 / setReturn 0x524070, uPlayerVergil::updateRoundTrip
// 0x4F7D50; the brief in Vibed/Vergil/v5_weapons.md "V5.2 part 2").
// Press melee with Force Edge held, hold 60 ticks, release (command 30): he throws the sword to a fixed point ahead
// (8 m, 1 m up; in the air 2.4 m ahead, 30 cm down) at 50 cm a tick. It stops at walls and hovers there spinning, hitting
// (pl030Shl group 11 / atk 19 every 8 ticks at Concentration 2) and pulling (group 14 / atk 31, a 5 m sphere, every 22),
// until 240 ticks pass or melee is pressed with Force Edge selected; then it flies back to him at 60 cm a tick (turning
// 30 degrees a tick, half speed while it turns) and is caught. RT Return (65 / 66, MoveDef files) starts from the same
// press (etc 12 = the sword is out). Ours (the user, 2026-12-05): with a lock-on target it homes on it and stays on it
// (SE has that code but never reaches it), and the return keeps cutting (SE's clears the hits).
// The charge effects and sounds are drive.cpp's fe_charge_fx_update. Not ported: the damage decay per re-arm (x0.9).
#include "vergil.hpp"

#include <windows.h>
#include <cmath>
#include <cstdio>

namespace {

constexpr uint32_t kIdRoundTrip = 63, kIdRoundTripAir = 64;
constexpr float kTurn = 0.41887903f;               // setLockOnTargetAngle's 24 degrees a tick
constexpr float kFrame = 240.0f;                    // RoundTrip_Frame (every Concentration level)
constexpr float kSpeed = 50.0f, kReturnSpeed = 60.0f, kSpin = 0.6f;   // RoundTrip_Speed / ReturnSpeed / AddRot
constexpr float kColFrame = 8.0f, kPullFrame = 22.0f;                 // RoundTrip_ColFrame[2], RoundTrip_PullColFrame
constexpr int kCol = 11, kAtk = 19, kPullCol = 14, kPullAtk = 31;      // pl030Shl
constexpr float kFailsafe = 600.0f;
constexpr int kFxSword = 0x4E, kFxStay = 0x62;      // ec130_22v3 on the sword, ec130_22v5 where it is
const char* const kModel = "model\\game\\wp043\\wp043";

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
};

// the spinning sword's whoosh (style bank, following the sword): SE uPlWpVergilForceEdge::update 0x524380 plays it while
// mIsRoundTrip each time mSeTimer runs out, then sets it to 6
constexpr int kSoundSpin = 0x6D;
constexpr float kSpinSoundFrames = 6.0f;

// the target's lock-on point now: its position plus the offset seen at the throw; false = gone or dead
bool target_point(RtFields* x, float* out) {
    if (!x->unit || !alive_enemy(x->unit)) return false;
    const float* q = reinterpret_cast<const float*>(static_cast<char*>(x->unit) + 0x30);
    for (int k = 0; k < 3; ++k) out[k] = q[k] + x->ofs[k];
    return true;
}

// a re-arm of the blade's hit (a new group: what it hit can be hit again)
void rearm(dmc4_shell s, RtFields* x, float dt) {
    x->col_timer += dt;
    if (x->col_timer >= kColFrame) {
        x->col_timer -= kColFrame;
        api->shells->set_collision(s, kCol, kAtk, 5.0f, 1);
    }
}

bool rt_ok() { return api->version >= 15 && api->shells && g_rt_cls >= 0; }

void set_spin(dmc4_shell s, float yaw) {
    const float q[4] = {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
    api->shells->set_rot(s, q);
}

// moveTarget(pos, speed, type 1) 0x5233C0: straight on when within ~25.8 degrees, else turn 30 degrees a tick about y at
// half speed. 1 = arrived
bool move_to(dmc4_shell s, RtFields* x, const float* goal, float speed, float dt) {
    float p[3];
    if (!api->shells->get_pos(s, p)) return false;
    const float step = (speed > 0.0f ? speed : 0.5f) * dt;
    float d[3] = {goal[0] - p[0], goal[1] - p[1], goal[2] - p[2]};
    const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len <= step) {
        api->shells->set_pos(s, goal);
        return true;
    }
    for (float& c : d) c /= len;
    const float vlen = std::sqrt(x->vel[0] * x->vel[0] + x->vel[1] * x->vel[1] + x->vel[2] * x->vel[2]);
    float v[3] = {d[0], d[1], d[2]};
    if (vlen > 0.0f) for (int k = 0; k < 3; ++k) v[k] = x->vel[k] / vlen;
    float out[3];
    if (d[0] * v[0] + d[1] * v[1] + d[2] * v[2] >= 0.9f) {
        for (int k = 0; k < 3; ++k) out[k] = d[k] * step;
    } else {
        float diff = std::atan2(d[0], d[2]) - std::atan2(v[0], v[2]);
        while (diff < 0.0f) diff += 6.2831853f;
        while (diff >= 6.2831853f) diff -= 6.2831853f;
        const float max_turn = dt * 0.5236f;
        float dir[3];
        if (max_turn > diff || max_turn > 6.2831853f - diff) {
            dir[0] = d[0]; dir[1] = d[1]; dir[2] = d[2];
        } else {
            const float a = diff >= 3.14159265f ? -max_turn : max_turn;
            const float c = std::cos(a), sn = std::sin(a);
            dir[0] = v[0] * c + v[2] * sn;
            dir[2] = -v[0] * sn + v[2] * c;
            dir[1] = d[1];
            const float n = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
            for (float& k : dir) k /= n;
        }
        for (int k = 0; k < 3; ++k) out[k] = dir[k] * step * 0.5f;
    }
    for (int k = 0; k < 3; ++k) x->vel[k] = out[k];
    const float np[3] = {p[0] + out[0], p[1] + out[1], p[2] + out[2]};
    api->shells->set_pos(s, np);
    return false;
}

void rt_update(dmc4_shell s, void* fields, float dt) {
    auto* x = static_cast<RtFields*>(fields);
    void* pl = api->shells->owner(s);
    VergilFields* f = pl ? fields_of(pl) : nullptr;
    x->spin += kSpin;   // per tick, as SE's (not scaled by dt)
    set_spin(s, x->yaw + x->spin);
    x->spin_sound_timer -= dt;
    if (x->spin_sound_timer <= 0.0f) {
        float sword_pos[3];   // at the sword's place each time (a sound following the shell would outlive it)
        if (pl && api->shells->get_pos(s, sword_pos)) play_sound(pl, kBankStyle, kSoundSpin, nullptr, -1, sword_pos);
        x->spin_sound_timer = kSpinSoundFrames;
    }
    if (x->state == 1 || x->state == 2) {   // ours: homing on the lock-on target, then staying on it
        rearm(s, x, dt);
        float goal[3];
        if (!target_point(x, goal)) {        // it died or went: hover where the sword is
            x->state = 0;
            if (!api->shells->get_pos(s, x->target)) return;
            return;
        }
        if (x->state == 1) {
            if (move_to(s, x, goal, kSpeed, dt)) x->state = 2;
        } else {
            api->shells->set_pos(s, goal);
        }
        return;
    }
    if (x->state == 0) {
        rearm(s, x, dt);
        x->pull_timer += dt;
        if (x->pull_timer >= kPullFrame) {
            x->pull_timer -= kPullFrame;
            api->shells->set_collision(s, kPullCol, kPullAtk, 5.0f, 1);
        }
        float p[3];
        if (!api->shells->get_pos(s, p)) return;
        const float d[3] = {x->target[0] - p[0], x->target[1] - p[1], x->target[2] - p[2]};
        const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (len < 0.01f) return;   // hovering
        const float step = kSpeed * dt;
        const float t = len <= step ? 1.0f : step / len;
        const float to[3] = {p[0] + d[0] * t, p[1] + d[1] * t, p[2] + d[2] * t};
        float hit[3];
        if (api->players->line_cast(p, to, 0x40400, hit)) return;   // a wall: it stays where it is
        api->shells->set_pos(s, to);
        return;
    }
    // coming back to his centre (getCenterPos: about 100 cm above his feet), still cutting on the way (ours, the user
    // 2026-12-05: SE's return clears the hits)
    rearm(s, x, dt);
    x->ret_timer += dt;
    float goal[3] = {0.0f, 0.0f, 0.0f};
    if (pl) {
        const float* q = &at<float>(pl, pf::kPos);
        goal[0] = q[0]; goal[1] = q[1] + 100.0f; goal[2] = q[2];
    }
    if (!pl || x->ret_timer >= kFailsafe || move_to(s, x, goal, kReturnSpeed, dt)) {
        if (f && f->rt_shell == s) { f->rt_out = 0; f->rt_shell = 0; }
        api->shells->end(s);
    }
}

void rt_destroy(dmc4_shell s, void*) {
    void* pl = api->shells->owner(s);
    VergilFields* f = pl ? fields_of(pl) : nullptr;
    if (f && f->rt_shell == s) { f->rt_out = 0; f->rt_shell = 0; }
}

// setReturn: no more hits, back toward him
void recall(VergilFields* f) {
    RtFields* x = f->rt_shell ? static_cast<RtFields*>(api->shells->fields(f->rt_shell)) : nullptr;
    if (!x) { f->rt_out = 0; f->rt_shell = 0; return; }
    if (x->state == 3) return;
    x->state = 3;
    x->ret_timer = 0.0f;
    x->vel[0] = x->vel[1] = x->vel[2] = 0.0f;
    api->shells->clear_collision(f->rt_shell);
    api->shells->set_collision(f->rt_shell, kCol, kAtk, 5.0f, 1);   // the return cuts too (ours)
    x->col_timer = 0.0f;
    f->rt_timer = 0.0f;
}

// setThrow(air): from his feet + O.y straight up to M x O (O = RoundTrip_OffsetPos / RoundTripAir_OffsetPos)
void throw_sword(void* pl, VergilFields* f, bool air) {
    if (f->rt_out || !rt_ok()) return;
    const float yaw = at<float>(pl, pf::kRotNow);
    const float oy = air ? -30.0f : 100.0f, oz = air ? 240.0f : 800.0f;
    const float* p = &at<float>(pl, pf::kPos);
    const float start[3] = {p[0], p[1] + oy, p[2]};
    const dmc4_shell s = api->shells->spawn(g_rt_cls, pl, start, yaw);
    if (!s) return;
    auto* x = static_cast<RtFields*>(api->shells->fields(s));
    x->target[0] = p[0] + std::sin(yaw) * oz;
    x->target[1] = p[1] + oy;
    x->target[2] = p[2] + std::cos(yaw) * oz;
    x->yaw = yaw;
    x->state = 0;
    float lp[3];
    if (void* u = api->players->lockon_target(pl, lp)) {   // ours: home on the lock-on target
        if (alive_enemy(u)) {
            const float* q = reinterpret_cast<const float*>(static_cast<char*>(u) + 0x30);
            x->unit = u;
            for (int k = 0; k < 3; ++k) x->ofs[k] = lp[k] - q[k];
            x->state = 1;
            const float d[3] = {lp[0] - start[0], lp[1] - start[1], lp[2] - start[2]};
            const float n = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (n > 0.0f) for (int k = 0; k < 3; ++k) x->vel[k] = d[k] / n * kSpeed;
        }
    }
    api->shells->set_model(s, is_clone(pl) ? wp::kForceEdgeVisionModel : kModel);   // a Doppelganger's: the afterimage copy
    set_spin(s, yaw);
    api->shells->set_collision(s, kCol, kAtk, 9999.0f, 1);   // the throw's own group, until the return
    shell_fx(s, kFxSword, true);
    shell_fx(s, kFxStay, true);
    f->rt_out = 1;
    f->rt_shell = s;
    f->rt_timer = kFrame;
}

// shared by both throws: SE's setBasic*Action pieces
float& vy(void* pl) { return at<float>(pl, pf::kVelY); }
float& ay(void* pl) { return at<float>(pl, pf::kAccY); }

void rt_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    switch (phase) {
    case 0:   // setBasicLandAction(1036)
        snap(pl);
        api->players->set_motion(pl, 0x40C, 4, 3.0f, 0.0f, 1.0f);
        se_turn(pl, kTurn);
        open_cancels(pl);
        ++phase;
        break;
    case 1:
        if (se_free(pl, f, 0x12)) {   // frame 50: away it goes
            throw_sword(pl, f, false);
            ++phase;
        }
        break;
    case 2:
        if (motion_end(pl)) {
            api->players->set_action_footwork(pl, 5.0f, 1);
            return;
        }
        break;
    }
    end_tick(pl, f);
}

void rt_air_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    se_speed(pl, f);
    if (phase == 0) {   // setBasicAirAtckAction(0x457, RountTripAir_SpeedY 5, _Gravity -0.2)
        api->players->set_motion(pl, 0x457, 4, 3.0f, 0.0f, 1.0f);
        clear_speed(pl);
        vy(pl) = 5.0f;
        ay(pl) = -0.2f;
        api->players->set_inertia_move(pl);
        se_turn(pl, kTurn);
        open_cancels(pl);
        f->rt_free2 = 0;
        ++phase;
        end_tick(pl, f);
        return;
    }
    if (phase == 1 && se_free(pl, f, 0x12)) {   // frames 26-30
        throw_sword(pl, f, true);
        phase = 2;
    }
    // checkEndBasicAirAtckAction: the drift, free2's gravity, landing, the fall at the end
    api->players->calc_speed_xz(pl, at<float>(pl, pf::kJumpAng));
    if (!f->rt_free2 && se_free(pl, f, 0x14)) {
        ay(pl) = fall_gravity(pl);
        f->rt_free2 = 1;
    }
    if (vy(pl) <= 0.0f && api->players->is_land(pl)) {
        api->players->set_action_land(pl);
        return;
    }
    if (motion_end(pl)) {
        api->players->set_action_fall(pl, 8, 20.0f, vy(pl), ay(pl));
        return;
    }
    end_tick(pl, f);
}

// command 30 (CMD_CHARGE_SHORT_OFF150): its hold, a u16 in the game's command data (DX9: data 0xC3DEC4, 16-byte steps;
// step 1 = the release, its frames at +0xA: 0xC3DEDE, 150; the brief's 0xC3DED2 was 12 bytes short). SE's
// uPlayerVergil::setupOtherParameter writes RoundTrip_ChargeFrame (60) into the shared table; here while a Vergil lives,
// and longer: kHold (the user, 2026-12-05: "another 0.5-1s" on SE's 60)
constexpr uint16_t kHold = 105;   // ticks: SE's 60 + 0.75 s
uint16_t* hold_frames() { return reinterpret_cast<uint16_t*>(0x00C3DEDE); }
void write_hold(uint16_t v) {
    DWORD old;
    if (!VirtualProtect(hold_frames(), sizeof(uint16_t), PAGE_EXECUTE_READWRITE, &old)) return;
    *hold_frames() = v;
    VirtualProtect(hold_frames(), sizeof(uint16_t), old, &old);
}

} // namespace

const uint32_t kRtRows[2][14] = {
    {2, kIdRoundTrip, 3, 1, 0x1E, 0xC, 0xFFFFFFFF, 0xD, 1, 0x03000001, 0, 0, 0, 0},
    {2, kIdRoundTripAir, 3, 1, 0x1E, 0xC, 0xFFFFFFFF, 0xD, 2, 0x03000001, 0, 0, 0, 0},
};

void register_round_trip() {
    for (const auto& row : kRtRows) api->players->add_move_row(self, character, row);
    api->players->add_move(self, character, kIdRoundTrip, &rt_tick);
    api->players->add_move(self, character, kIdRoundTripAir, &rt_air_tick);
    if (api->version >= 15 && api->shells) {
        dmc4_shell_class c = {};
        c.size = sizeof c;
        c.name = "RoundTripSword";
        c.fields_size = sizeof(RtFields);
        c.update = rt_update;
        c.destroy = rt_destroy;
        g_rt_cls = api->shells->register_class(self, &c);
    }
}

void round_trip_hold(bool vergil) {
    if (*hold_frames() == (vergil ? kHold : 150)) return;
    if (*hold_frames() != kHold && *hold_frames() != 150 && *hold_frames() != 60) return;   // not ours or the game's
    write_hold(vergil ? kHold : 150);
}

// every tick (slot 146): the sword's clock and the recall (updateRoundTrip: the timer, or a melee press with Force Edge
// selected; the press also starts RT Return through its row)
void round_trip_update(void* pl, VergilFields* f) {
    if (!f->rt_out) return;
    if (!f->rt_shell || !api->shells->fields(f->rt_shell)) {
        f->rt_out = 0;
        f->rt_shell = 0;
        return;
    }
    f->rt_timer -= delta(pl);
    const bool press = held_weapon(pl) == wp::kForceEdge && (at<uint32_t>(pl, pf::kBtnTrg) & 1);
    if (f->rt_timer <= 0.0f || press) recall(f);
}
