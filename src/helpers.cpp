// helpers.cpp: small helpers over DX9 uPlayer fields shared by the modules.
#include "vergil.hpp"

void clear_speed(void* pl) {   // uPlayer::clearSpd
    static const uintptr_t kSpeed[] = {0xEC0, 0xEC4, 0xEC8, 0xED0, 0xED4, 0xED8};
    for (int i = 0; i < 6; ++i) at<float>(pl, kSpeed[i]) = 0.0f;
}


VergilFields* fields_of(void* pl) { return static_cast<VergilFields*>(api->players->class_fields(pl)); }
float delta(void* pl) { return at<float>(pl, pf::kDelta); }
void face(void* pl, float yaw) { at<float>(pl, pf::kRotTarget) = yaw; at<float>(pl, pf::kRotNow) = yaw; }
float frame(void* pl) { return at<float>(pl, pf::kFrame); }
bool motion_end(void* pl) { return at<uint8_t>(pl, pf::kFrameEnd) == 1; }
uint32_t motion_word(void* pl) { return at<uint32_t>(pl, pf2::kMotionWord) & 0xFFFF; }

float rad_clamp(float a) {
    while (a > 3.14159265f) a -= 6.28318531f;
    while (a < -3.14159265f) a += 6.28318531f;
    return a;
}
float back_yaw(void* pl) { return rad_clamp(at<float>(pl, pf::kRotNow) + 3.14159265f); }   // cRotateCtrl::getInverse

// SE's mIsCancelCehckEnable = 1: the motion's cancel windows may start moves. The windows themselves are SE's, from his
// cancel table (nativePC\chartbl\pl030.bin, tools\make_chartbl.py: scripts built from SE's LMT events for the trick and
// Judgement Cut motions)
void open_cancels(void* pl) {
    at<uint8_t>(pl, pf::kCancelGate) = 1;
}

// uPlayer::setJumpStat / setLandStat (inlined in DX9): the ground snap (mActLimit bit 0) and stand / jump (mActStat 1 / 2)
void set_jump_stat(void* pl, bool set_ang) {
    at<uint32_t>(pl, pf::kActLimit) &= ~1u;
    uint32_t& s = at<uint32_t>(pl, pf2::kActStat);
    s = (s & ~3u) | 2;
    if (set_ang) at<float>(pl, pf::kJumpAng) = at<float>(pl, pf::kRotTarget);
}
void set_land_stat(void* pl, bool fall_check) {
    uint32_t& s = at<uint32_t>(pl, pf2::kActStat);
    s = (s & ~3u) | 1;
    uint32_t& l = at<uint32_t>(pl, pf::kActLimit);
    l = fall_check ? l | 1u : l & ~1u;
}
// the ground snap, every tick of a ground move (vanilla ground attacks set it; Vibed/RE/player_move_pipeline.md)
void snap(void* pl) { at<uint32_t>(pl, pf::kActLimit) |= 1u; }
// cRotateCtrl::request (DX9 0x458210): turn toward `yaw` at most `max` radians a tick (the rotate update steps mNow)
void rotate_request(void* pl, float yaw, float max) {
    at<float>(pl, pf::kRotTarget) = yaw;
    if (std::fabs(rad_clamp(yaw - at<float>(pl, pf::kRotNow))) >= 1.1920929e-7f) {
        at<float>(pl, pf2::kRotMax) = max;
        at<uint8_t>(pl, pf2::kRotIsMove) = 1;
    } else {
        at<float>(pl, pf::kRotNow) = yaw;
        at<uint8_t>(pl, pf2::kRotIsMove) = 0;
    }
}
// the lock-on target's yaw, for setLockOnTargetAngle's turns; false = no lock-on
bool lockon_yaw(void* pl, float* yaw) {
    float t[3];
    if (!api->players->lockon_target(pl, t)) return false;
    *yaw = api->players->target_angle(pl, t);
    return true;
}
// pl_param[94]: the fall gravity (-1.5), what setActionFall's 1000000 stands for
float fall_gravity(void* pl) {
    const uintptr_t data = at<uintptr_t>(pl, pf2::kPlParam);
    return data ? *reinterpret_cast<const float*>(data + 376) : -1.5f;
}
// SE motion-speed events (group 2 0x15 / 0x16: setSpeedMotionSeq(work / 100) on every controller, held until set again;
// 0x16 wins) on the motion playing now, for the motions of the plugin's coded moves
// SE (uPlayerSE::preCheckMotionSeq 0x4C1BE0) sets 1.0 every tick on a controller whose speed came from such a window,
// until the next motion request, then onMotionSeq_Page2 re-applies the window's speed while its bit is on: after the
// window the motion plays at 1.0, not at the requested speed (re-check 2026-12-04: Trick Side's end slide, the air
// arrival and the cut motions kept the window's speed to their end)
void se_speed(void* pl, VergilFields* f) {
    const uint32_t m = motion_word(pl);
    const float fr = frame(pl);
    const SeWindow* w = se_window(m, 0x16, fr);
    if (!w) w = se_window(m, 0x15, fr);
    if (w) {
        api->players->set_motion_speed(pl, w->work / 100.0f);
        f->seq_speed_motion = (uint16_t)m;
    } else if (f->seq_speed_motion == (uint16_t)m) {
        api->players->set_motion_speed(pl, 1.0f);
        f->seq_speed_motion = 0xFFFF;
    }
}
// the attack id, the old one kept (SE setAtckId: mAtckIdOld = mAtckId)
void set_atck_id(void* pl, uint32_t id) {
    at<uint32_t>(pl, pf2::kAtckIdOld) = at<uint32_t>(pl, pf::kAtckId);
    at<uint32_t>(pl, pf::kAtckId) = id;
}
// initJumpBegin (vtable slot 109, thiscall(type)): 0 JUMP_NORM_BEGIN, 4 JUMP_EMJUMP_BEGIN
void init_jump_begin(void* pl, int type) {
    using Fn = void(__fastcall*)(void*, void*, int);
    reinterpret_cast<Fn>((*reinterpret_cast<uintptr_t**>(pl))[109])(pl, nullptr, type);
}
// the body collision manager's weight type (uCollisionMgr +0xD0 mWeightType, via mCollMgr +0x1E8C): -1 WT_NO_WEIGHT
// (SE's air trick warp: no body push), 5 WT_MIDDLE0 (normal; setActionUpperBdy writes it on every action change)
void body_weight(void* pl, int32_t w) {
    if (const uintptr_t mgr = at<uintptr_t>(pl, 0x1E8C)) *reinterpret_cast<int32_t*>(mgr + 0xD0) = w;
}
// free0 of the motion playing now, seen over the frames played since last tick (a fast motion can step over a frame)
int se_free0(void* pl, VergilFields* f) {
    const float fr = frame(pl), prev = f->cut_prev_frame;
    const SeWindow* w = se_window(motion_word(pl), 0x12, fr, prev < fr ? prev : -0.001f);
    return w ? w->work : 0;
}

// cAirTrickCtrl::updateTargetPos: the arrival point. The side offset is fixed on the first call with mGround = 0 (SE's
// beginAction clears it first), so it is always OffsetZAir: 100 + 85 cm short of the target, 150 cm below its point.
bool alive_enemy(void* u) { return u && api->game->in_moveline(u, 15); }
void play_sound(void* player, int bank, int id, void* owner, int joint, const float* pos3) {
    if (api->version >= 22) api->players->sound(player, bank, id, owner, joint, pos3);
}
void stop_sound(void* player, int bank, int id) {
    if (api->version >= 22) api->players->sound_stop(player, bank, id);
}
// a looping request and its stop: his only. The stop is for every owner of the id (the API has no per-owner stop) and the
// Doppelganger's bank is his, so a clone's action change would end his loops, and a clone's loop only its own stop
// could end: clones play the one-shots alone
void play_loop_sound(void* player, int bank, int id, void* owner, int joint) {
    if (!is_clone(player)) play_sound(player, bank, id, owner, joint);
}
void stop_loop_sound(void* player, int bank, int id) {
    if (!is_clone(player)) stop_sound(player, bank, id);
}
bool within(void* pl, const float* q, bool limit) {
    if (!limit) return true;
    const float* p = &at<float>(pl, pf::kPos);
    const float dx = q[0] - p[0], dy = q[1] - p[1], dz = q[2] - p[2];
    return dx * dx + dy * dy + dz * dz <= ds::kMaxDistance * ds::kMaxDistance;
}
// getLockOnTarget(a, b, 0) (vtable slot 170): a cLockOnTarget, +8 its unit, +0x10 its lock-on point, +0x24 mPlLength
// (distance to him). (1, 0, 0) = the lock-on; (0, 0, 0) = held lock-on only; (1, 1, 0) = also the soft (long) target.
uintptr_t lock_target(void* pl, int a, int b) {
    using Fn = uintptr_t(__fastcall*)(void*, void*, int, int, int);
    const uintptr_t t = reinterpret_cast<Fn>((*reinterpret_cast<uintptr_t**>(pl))[170])(pl, nullptr, a, b, 0);
    return t && *reinterpret_cast<void**>(t + 8) ? t : 0;
}
void* lock_unit(uintptr_t t) { return t ? *reinterpret_cast<void**>(t + 8) : nullptr; }
float lock_length(uintptr_t t) { return *reinterpret_cast<float*>(t + 0x24); }
uint32_t rnd_next(uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }   // from game state: rolls back
float rnd_unit(uint32_t& s) { return (float)(rnd_next(s) & 0xFFFF) / 65535.0f; }
