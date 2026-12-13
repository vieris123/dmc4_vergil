// helpers.cpp: small helpers over DX9 uPlayer fields shared by the modules.
#include "vergil.hpp"

void clear_speed(void* player) {   // uPlayer::clearSpd
    static const uintptr_t kSpeed[] = {pf::kVelX, pf::kVelY, pf::kVelZ, pf::kAccX, pf::kAccY, pf::kAccZ};
    for (uintptr_t offset : kSpeed) at<float>(player, offset) = 0.0f;
}

// his fields, NULL for anyone else: class_fields answers for every plugin class, so another plugin's character (co-op)
// would hand back its own memory
VergilFields* fields_of(void* player) {
    if (!player || api->players->character_of(player) != character) return nullptr;
    return static_cast<VergilFields*>(api->players->class_fields(player));
}
float delta(void* pl) { return at<float>(pl, pf::kDelta); }
void face(void* pl, float yaw) { at<float>(pl, pf::kRotTarget) = yaw; at<float>(pl, pf::kRotNow) = yaw; }
float frame(void* pl) { return at<float>(pl, pf::kFrame); }
bool motion_end(void* pl) { return at<uint8_t>(pl, pf::kFrameEnd) == 1; }
uint32_t motion_word(void* pl) { return at<uint32_t>(pl, pf::kMotionWord) & 0xFFFF; }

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
// every way out at once: attacks (C_NORM0, C_COMMAND), jump, taunt, guns, movement (C_ALL) open (mStat 2), as a
// motion's .ctn would open them at its recovery (the coded moves' landings, ours)
void open_all_cancels(void* pl) {
    open_cancels(pl);
    constexpr int kOpen = 2, kCancelSize = 0x2C;
    for (const int window : {0, 3, 4, 5, 6, 7})   // C_NORM0, C_COMMAND, C_JUMP, C_CHOUHATSU, C_GUN, C_ALL
        at<int>(pl, pf::kMotCncl + window * kCancelSize + 4) = kOpen;
}

// uPlayer::setJumpStat / setLandStat (inlined in DX9): the ground snap (mActLimit bit 0) and stand / jump (mActStat 1 / 2)
void set_jump_stat(void* pl, bool set_ang) {
    at<uint32_t>(pl, pf::kActLimit) &= ~1u;
    uint32_t& stat = at<uint32_t>(pl, pf::kActStat);
    stat = (stat & ~3u) | 2;
    if (set_ang) at<float>(pl, pf::kJumpAng) = at<float>(pl, pf::kRotTarget);
}
void set_land_stat(void* pl, bool fall_check) {
    uint32_t& stat = at<uint32_t>(pl, pf::kActStat);
    stat = (stat & ~3u) | 1;
    uint32_t& limit = at<uint32_t>(pl, pf::kActLimit);
    limit = fall_check ? limit | 1u : limit & ~1u;
}
// the ground snap, every tick of a ground move (vanilla ground attacks set it; Vibed/RE/player_move_pipeline.md)
void snap(void* pl) { at<uint32_t>(pl, pf::kActLimit) |= 1u; }
// cRotateCtrl::request (DX9 0x458210): turn toward `yaw` at most `max` radians a tick (the rotate update steps mNow)
void rotate_request(void* pl, float yaw, float max) {
    at<float>(pl, pf::kRotTarget) = yaw;
    if (std::fabs(rad_clamp(yaw - at<float>(pl, pf::kRotNow))) >= 1.1920929e-7f) {
        at<float>(pl, pf::kRotMax) = max;
        at<uint8_t>(pl, pf::kRotIsMove) = 1;
    } else {
        at<float>(pl, pf::kRotNow) = yaw;
        at<uint8_t>(pl, pf::kRotIsMove) = 0;
    }
}
// the lock-on target's yaw, for setLockOnTargetAngle's turns at a move's start; false = no lock-on. This asks the game's
// getLockOnTarget, which picks a target as it goes: every tick, he couldn't switch targets (held_lockon_yaw for those)
bool lockon_yaw(void* player, float* yaw) {
    float point[3];
    if (!api->players->lockon_target(player, point)) return false;
    *yaw = api->players->target_angle(player, point);
    return true;
}
// the same for the target the lock-on holds now, only reading (API 19 lockon_current): for checks made every tick
bool held_lockon_yaw(void* player, float* yaw) {
    float point[3];
    if (!api->players->lockon_current(player, point)) return false;
    *yaw = api->players->target_angle(player, point);
    return true;
}
// a float of the player parameter block (pf::kParam*), `fallback` without one
float pl_param(void* player, int index, float fallback) {
    const uintptr_t data = at<uintptr_t>(player, pf::kPlParam);
    return data ? reinterpret_cast<const float*>(data)[index] : fallback;
}
// pl_param[94]: the fall gravity (-1.5), what setActionFall's kFallGravityParam stands for
float fall_gravity(void* player) { return pl_param(player, pf::kParamFallGravity, -1.5f); }
// SE motion-speed events (group 2 0x15 / 0x16: setSpeedMotionSeq(work / 100) on every controller, held until set again;
// 0x16 wins) on the motion playing now, for the motions of the plugin's coded moves
// SE (uPlayerSE::preCheckMotionSeq 0x4C1BE0) sets 1.0 every tick on a controller whose speed came from such a window,
// until the next motion request, then onMotionSeq_Page2 re-applies the window's speed while its bit is on: after the
// window the motion plays at 1.0, not at the requested speed (re-check 2026-12-04: Trick Side's end slide, the air
// arrival and the cut motions kept the window's speed to their end)
void se_speed(void* pl, VergilFields* f) {
    const uint32_t motion = motion_word(pl);
    const float now = frame(pl);
    const SeWindow* window = se_window(motion, 0x16, now);
    if (!window) window = se_window(motion, 0x15, now);
    if (window) {
        api->players->set_motion_speed(pl, window->work / 100.0f);
        f->seq_speed_motion = (uint16_t)motion;
    } else if (f->seq_speed_motion == (uint16_t)motion) {
        api->players->set_motion_speed(pl, 1.0f);
        f->seq_speed_motion = 0xFFFF;
    }
}
// the attack id, the old one kept (SE setAtckId: mAtckIdOld = mAtckId)
void set_atck_id(void* pl, uint32_t id) {
    at<uint32_t>(pl, pf::kAtckIdOld) = at<uint32_t>(pl, pf::kAtckId);
    at<uint32_t>(pl, pf::kAtckId) = id;
}
// initJumpBegin (his slot 109, init_jump_begin_slot): 0 JUMP_NORM_BEGIN, 4 JUMP_EMJUMP_BEGIN
void init_jump_begin(void* pl, int type) { init_jump_begin_slot(pl, nullptr, type); }
// the body collision manager's weight type (uCollisionMgr +0xD0 mWeightType): -1 WT_NO_WEIGHT (SE's air trick warp: no
// body push), 5 WT_MIDDLE0 (normal; setActionUpperBdy writes it on every action change)
void body_weight(void* pl, int32_t weight) {
    if (const uintptr_t manager = at<uintptr_t>(pl, pf::kCollMgr)) *reinterpret_cast<int32_t*>(manager + 0xD0) = weight;
}

// ---- the coded moves' ticks (dmc4_hook add_move): the motion frame last tick, for the SE event windows ----
// begin_tick at the start of a move's tick (a new motion restarts the window scan from its frame 0), end_tick at its end;
// window_crossed between them: the window of `bit` on the playing motion that any frame since last tick fell in (a fast
// motion steps over single-frame windows)
void begin_tick(void* player, VergilFields* fields) {
    const uint32_t motion = motion_word(player);
    if (motion != fields->move_motion) {
        fields->move_motion = (uint16_t)motion;
        fields->move_prev_frame = 0.0f;
    }
}
const SeWindow* window_crossed(void* player, VergilFields* fields, uint8_t bit) {
    const float now = frame(player);
    const float since = fields->move_prev_frame < now ? fields->move_prev_frame : 0.0f;
    return se_window_since(motion_word(player), bit, now, since);
}
void end_tick(void* player, VergilFields* fields) { fields->move_prev_frame = frame(player); }
// restart the scan on the next tick (a motion set again from its start: the same motion word)
void restart_windows(VergilFields* fields) {
    fields->move_prev_frame = 0.0f;
    fields->move_motion = 0xFFFF;
}

// setLockOnTargetAngle(1, 0, 0, 0, max, 0): toward the lock-on target, else toward the stick when it's held
static void se_turn_now(void* player, bool held_only) {
    float yaw;
    if (held_only ? held_lockon_yaw(player, &yaw) : lockon_yaw(player, &yaw)) rotate_request(player, yaw, trick::kTurnLockOn);
    else if (at<uint32_t>(player, pf::kStickDir)) rotate_request(player, at<float>(player, pf::kStickYaw), trick::kTurnLockOn);
}
// Ours (the user, 2026-12-05: the reversal is "kinda frame perfect", "make it slightly looser"): SE turns once, on the
// move's first tick, so lock-on had to be released and the stick flicked by then; the turn is asked again on the next
// kTurnGrace ticks (turn_grace_update, before the move's tick), so a release or flick that comes a little late counts.
// The MoveDef runner does the same for its lockon_turn stages (kTurnGraceTicks).
constexpr uint8_t kTurnGrace = 3;
void se_turn(void* player) {
    se_turn_now(player, false);
    if (VergilFields* fields = fields_of(player)) {
        fields->turn_grace = kTurnGrace;
        fields->turn_atck = (uint8_t)at<uint32_t>(player, pf::kAtckId);
    }
}
void turn_grace_update(void* player, VergilFields* fields) {
    if (!fields->turn_grace) return;
    --fields->turn_grace;
    if (at<int>(player, pf::kAction) != kActAttack || (uint8_t)at<uint32_t>(player, pf::kAtckId) != fields->turn_atck) {
        fields->turn_grace = 0;
        return;
    }
    se_turn_now(player, true);
}

// ---- small shared tests and steps ----
bool melee_held(void* player) { return (at<uint32_t>(player, pf::kBtnOn) & kBtnMelee) != 0; }
bool gun_held(void* player) { return (at<uint32_t>(player, pf::kBtnOn) & kBtnGun) != 0; }
bool lock_held(void* player) { return (at<uint32_t>(player, pf::kBtnOn) & kBtnLockOn) != 0; }
bool pressed(void* player, uint32_t buttons) { return (at<uint32_t>(player, pf::kBtnTrg) & buttons) != 0; }
bool no_change_pending(void* player) { return at<int32_t>(player, pf::kEnableShortId) == at<int32_t>(player, pf::kShortId); }
bool turning(void* player) { return at<uint8_t>(player, pf::kRotIsMove) != 0; }
float& vel_y(void* player) { return at<float>(player, pf::kVelY); }
float& acc_y(void* player) { return at<float>(player, pf::kAccY); }
// on the ground and not rising (the air moves' landing test)
bool landed(void* player) { return vel_y(player) <= 0.0f && api->players->is_land(player); }
bool in_action(void* player, int action) { return at<int>(player, pf::kAction) == action; }
// a motion on the whole body, the coat following (requestSetMotion forcible: attribute, blend frames, first frame)
void play(void* player, int motion, uint32_t attr, float interp, float start, float speed) {
    api->players->set_motion(player, motion, attr, interp, start, speed);
}
// the fall after an air move: setActionFall(ATCK_AFTER, 20 frames' blend, this upward speed, the player's gravity)
void fall_after_move(void* player, float speed_y) {
    api->players->set_action_fall(player, kJumpAtckAfter, 20.0f, speed_y, kFallGravityParam);
}
// a move's end: footwork on the ground, else the fall (from a standstill)
void footwork_or_fall(void* player, float interp) {
    if (api->players->is_land(player)) api->players->set_action_footwork(player, interp, 1);
    else fall_after_move(player, 0.0f);
}
// start attack `id` now and run its first tick in this one (the coded moves' hand-offs)
void start_attack(void* player, uint32_t id, void (*tick)(void*, uint32_t)) {
    api->players->set_action_atck(player, id);
    if (tick) tick(player, id);
}
// the horizontal distance between two game points (cm)
float dist_xz(const float* from, const float* to) {
    const float dx = to[0] - from[0], dz = to[2] - from[2];
    return std::sqrt(dx * dx + dz * dz);
}
float length3(const float* vector) { return std::sqrt(vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2]); }
// `offset` (x side, y up, z forward) turned by `yaw` and added to `origin`
void offset_by_yaw(const float* origin, float yaw, const float* offset, float out[3]) {
    const float sin_yaw = std::sin(yaw), cos_yaw = std::cos(yaw);
    out[0] = origin[0] + offset[0] * cos_yaw + offset[2] * sin_yaw;
    out[1] = origin[1] + offset[1];
    out[2] = origin[2] - offset[0] * sin_yaw + offset[2] * cos_yaw;
}
// a unit's position (any unit: enemies, his own)
const float* unit_pos(void* unit) { return &at<float>(unit, pf::kPos); }
// a random seed from game state that rolls back and is the same on every machine (netplay): his own tick count (in
// his fields), his player slot (a Doppelganger: its owner's + 4) and a salt for the call site; never 0. Not
// api->frame_count() (counted from boot, not rewound) or the serial (a process-wide counter)
uint32_t seed_for(void* player, uint32_t salt) {
    const VergilFields* fields = fields_of(player);
    int slot = api->players->index_of(player);
    if (slot < 0) {
        void* owner = api->players->clone_owner(player);
        slot = owner ? api->players->index_of(owner) + 4 : 8;
    }
    const uint32_t ticks = fields ? fields->ticks : 0u;
    uint32_t seed = ticks * 2654435761u ^ salt * 40503u ^ (uint32_t)(slot + 1) * 0x9E3779B9u;
    return seed ? seed : 0x2545F491u;
}

// cUnit +4 mAttr, bit 11 UATTR_DRAW (dmc4_hook sdk/cUnit.hpp)
constexpr uintptr_t kUnitAttr = 4;
constexpr uint32_t kUnitAttrDraw = 0x800;
void set_hidden(void* player, uint8_t reason, bool hidden) {
    VergilFields* fields = fields_of(player);
    if (!fields) return;
    const uint8_t before = fields->hidden_by;
    fields->hidden_by = hidden ? (uint8_t)(before | reason) : (uint8_t)(before & ~reason);
    if ((before != 0) == (fields->hidden_by != 0)) return;   // the bit only changes with the first / last reason
    uint32_t& attr = at<uint32_t>(player, kUnitAttr);
    attr = fields->hidden_by ? (attr & ~kUnitAttrDraw) : (attr | kUnitAttrDraw);
}
bool hidden_for(void* player, uint8_t reason) {
    const VergilFields* fields = fields_of(player);
    return fields && (fields->hidden_by & reason) != 0;
}
void shell_sound_here(dmc4_shell shell, void* player, int id) {
    float shell_pos[3];
    if (player && api->shells->get_pos(shell, shell_pos)) play_sound(player, kBankStyle, id, nullptr, -1, shell_pos);
}

bool alive_enemy(void* u) { return u && api->game->in_moveline(u, 15); }
void play_sound(void* player, int bank, int id, void* owner, int joint, const float* pos3) {
    api->players->sound(player, bank, id, owner, joint, pos3);
}
void stop_sound(void* player, int bank, int id) {
    api->players->sound_stop(player, bank, id);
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
LockPick lock_pick(void* player, bool lock, bool soft) {
    LockPick pick;
    pick.unit = api->players->lockon_pick(player, lock ? 1 : 0, soft ? 1 : 0, pick.point, &pick.distance);
    return pick;
}
uint32_t rnd_next(uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }   // from game state: rolls back
float rnd_unit(uint32_t& s) { return (float)(rnd_next(s) & 0xFFFF) / 65535.0f; }
