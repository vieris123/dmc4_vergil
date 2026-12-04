// vergil_plugin.cpp: Special Edition Vergil as a player class (Vibed/Vergil/README.md). Plugin API 13.
//
// The class "Vergil" (file prefix pl030) is copied from Dante's (Decision 1: Dante is the placeholder), with memory of
// his own (VergilFields). His files (models, coat chains, motion banks, walk / run remaps) come from his character file
// nativePC\character\vergil.xml. V3 M1 (Vibed/Vergil/v3_moves.md): his movement slots, as SE's uPlayerVergil has them
// with the Yamato in hand (Beowulf / Force Edge are V5): battle footwork, lock-on stance, taunts, flips, and the shared
// uPlayer code in place of Dante's styles and air hike. "Play as Vergil" makes him player 1 of every room built from
// then on; it's off by default (the plugin's setting "play", or the environment variable DMC4_VERGIL_PLAYER1=1 for test
// runs). The panel shows whether player 1 is his class.
// Build: build.bat at the repo root (32-bit MSVC, needs a dmc4_hook checkout). Install: copy build\vergil.dll into the
// game folder's plugins\.
#include "dmc4_plugin.h"
#include "imgui.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static const dmc4_api* api;
static dmc4_plugin* self;
static int character = -1;   // his character number

// His own members, after Dante's object. Placeholder content for now: a tag to prove the memory is his, and a counter
// his create / destroy keep.
struct VergilFields {
    uint32_t tag;        // 'VRGL' once created
    uint32_t serial;     // which Vergil this is (1, 2, ...)
    float concentration; // V6
    uint32_t taunts;     // taunts so far: picks between a rank's two (SE rolls MtRandom; this rolls back with him)
    // the tricks (SE uPlayerVergil::cAirTrickCtrl and his trick members)
    void* trick_target;      // the air trick's target unit
    float trick_point[4];    // its lock-on point (game cm), kept when the lock-on goes
    float trick_offset[4];   // the arrival offset beside the target, fixed at the warp's start
    float timer0, timer1;    // the state functions' mActTimer[0] / [1]
    float trick_wait;        // frames before the next air trick (cAirTrickCtrl::mWaitFrame)
    uint8_t trick_ground;    // the air trick lands on the ground (mGround)
    uint8_t trick_up_count;  // Trick Ups since he last stood (mTrickUpCount: one per air time)
    uint8_t trick_right;     // Trick Side goes to his right (SE mJump.type JUMP_TYPE_R)
    uint8_t trick_side_air;  // Trick Side started in the air
    float trick_yaw;         // the direction a trick moves him (mJump.moveAng)
    // Judgement Cut: SE uPlayerVergil::cDSlashCtrl (charge / release) ...
    uint8_t ds_update, ds_set_action, ds_just_release, ds_just_reserve, ds_enable_seq, ds_just_right;
    uint8_t clear_on_action;   // SE mSetActionClearSpeed: the next action starts at zero speed (Trick Side / Down)
    uint8_t ds_free2;          // the air cut switched to the fall gravity at free2
    void* ds_target;          // the cut's target (mDSlashCtrl.mpTarget) and its lock-on point
    float ds_target_pos[3];
    float cut_prev_frame;     // the motion frame last tick (single-frame windows at 1.2x speed)
    float ds_interval;        // mTameJustInterval: frames before the next charge-loop just window
    void* last_hit[4];        // the enemies he hit last, newest first (SE cLastAttackCtrl, 10 there)
    float ds_just_time, ds_tame_time, ds_tame_window, ds_no_reset;
    float ds_reserve_srt, ds_reserve_end;   // the just-release buffer: frames before the motion's just frame
    uint32_t ds_motion, ds_atck_id, ds_action;   // last tick's motion word / attack id / action (motion / attack starts)
    // ... the cut actions (mActTimer[0] / mActCnt[0]) and their hits (uPlVergilShell_DSlash: a place and its clock)
    float cut_timer;
    uint32_t cut_count;
    struct CutHit { float pos[3]; float age; uint8_t hits, active, just, pad; } cut_hits[4];
    uint8_t ds_held;          // melee was held last tick (a release seen after a hit stop, which skips slot 153)
    uint8_t pad0[3];
    float ds_prev_frame;      // the motion frame last tick (windows stepped over at high motion speed)
    uint8_t ds_trick;         // a trick (or its fall) is on: Judgement Cut releases count as from an attack (ours)
    uint8_t ds_hold;          // ticks melee has been held without a break (255 cap)
    uint8_t reserved[2];
};
static_assert(sizeof(VergilFields) == 256, "keep the size a multiple of 16");

// ---- his slots (DX9 Dante's vtable numbering; SE uPlayerVergil's numbers in Vibed/RE/vergil_se.md) ----
// The DX9 uPlayer fields they use (dmc4_hook sdk/uPlayer.hpp): the action phase mBdyAction[1].phase +0x1504, the
// action number +0x14F0, mMotionFrameEnd[0] +0x2A54, the velocity +0xEC0 / +0xED0, the lock-on stance mPose: motTbl
// +0x16DC, minRad / maxRad +0x16E8 / +0x16EC.
template <typename T> static T& at(void* p, uintptr_t off) { return *reinterpret_cast<T*>(static_cast<char*>(p) + off); }

static void clear_speed(void* pl) {   // uPlayer::clearSpd
    static const uintptr_t kSpeed[] = {0xEC0, 0xEC4, 0xEC8, 0xED0, 0xED4, 0xED8};
    for (int i = 0; i < 6; ++i) at<float>(pl, kSpeed[i]) = 0.0f;
}

// SE uPlayerVergil::poseMotionTblRockon (0x12439F8): the lock-on stance motions, 6 directions x 7 (his bank 2)
static const int kPoseRockon[6][7] = {
    {0x209, 0x209, 0x209, 0x209, 0x209, 0x209, 0x209}, {0x217, 0x217, 0x217, 0x217, 0x217, 0x217, 0x217},
    {0x228, 0x228, 0x228, 0x228, 0x228, 0x228, 0x228}, {0x210, 0x210, 0x210, 0x210, 0x210, 0x210, 0x210},
    {0x221, 0x221, 0x221, 0x221, 0x221, 0x221, 0x221}, {0x202, 0x202, 0x202, 0x202, 0x202, 0x202, 0x202},
};

// 106 getBattleFootworkMotionNo (SE 173): 0x200 with the Yamato (Beowulf 0x300, Force Edge 0x400: V5)
static int __fastcall battle_footwork(void*, void*) { return 0x200; }

// 140 setupLongWeaponChange (SE 214): the base's, then his stance table and its +-70 degree limit
static void __fastcall long_weapon_change(void* pl, void*) {
    using Fn = void(__fastcall*)(void*, void*);
    reinterpret_cast<Fn>(api->players->base_slot(character, 140))(pl, nullptr);
    at<const void*>(pl, 0x16DC) = kPoseRockon;
    at<float>(pl, 0x16E8) = -1.2217305f;
    at<float>(pl, 0x16EC) = 1.2217305f;
}

// 142 checkWJumpBegin (SE 216 is uPlayer's): no air hike (Dante's 142 adds it)
static bool __fastcall wall_jump_begin(void* pl, void*) {
    using Fn = bool(__fastcall*)(void*, void*);
    return reinterpret_cast<Fn>(api->players->player_slot(142))(pl, nullptr);
}

// 150 checkJumpBegin: Dante's (the jump, the lock-on jumps), without its Gilgamesh jump. With Gilgamesh held (+0x1DC0
// mWeaponCtrl's held sword = 5, from Dante's loadout his class still carries) and checkHaveGmJump, Dante's 0x7B8570 makes
// the jump setAction(42), his GilgameshRollingBegin; 42 is Vergil's Trick Down air, so a jump played it ("neutral jump
// does an instant Trick Down", 2026-12-04, back whenever Gilgamesh was the held weapon). The held sword is moved off 5
// for the call (only that branch reads it there). uPlayer's slot 150 is a stub (returns 0): the jump is per class.
static bool __fastcall jump_begin(void* pl, void*) {
    int32_t& held = at<int32_t>(pl, 0x1DC0);
    const int32_t keep = held;
    if (held == 5) held = -1;
    using Fn = bool(__fastcall*)(void*, void*);
    const bool r = reinterpret_cast<Fn>(api->players->base_slot(character, 150))(pl, nullptr);
    held = keep;
    return r;
}

// 147 checkBeforeAction (SE 224): a released Judgement Cut first (SE checkBeforeAction_DSlash), then uPlayer's (dash,
// holy action, weapon change), without Dante's style actions
static bool cut_begin(void* pl, VergilFields* f);
static VergilFields* fields_of(void* pl);
static bool __fastcall before_action(void* pl, void*) {
    if (cut_begin(pl, fields_of(pl))) return true;
    using Fn = bool(__fastcall*)(void*, void*);
    return reinterpret_cast<Fn>(api->players->player_slot(147))(pl, nullptr);
}

// 160 setProvokeMtn (SE 240): his taunts by style rank (bank 0 blocks 150-153, 158, 166)
static void __fastcall taunt(void* pl, void*) {
    auto* f = static_cast<VergilFields*>(api->players->class_fields(pl));
    const uint32_t pick = f ? f->taunts++ & 1 : 0;
    const float r = api->game->style_rank();
    const int rank = r >= 0.0f && r < 8.0f ? static_cast<int>(r) : -1;   // E D C B A S SS SSS = 0-7
    int motion = 150;
    if (rank >= 0 && rank <= 2) motion = 150 + pick;
    else if (rank == 3 || rank == 4) motion = 152 + pick;
    else if (rank == 5 || rank == 6) motion = pick ? 166 : 158;
    else if (rank == 7) motion = 158;
    api->players->set_motion(pl, motion, 0, 10.0f, 0.0f, 1.0f);
}

// 164 moveActFlipped (SE 247) / 166 moveActFlip (SE 249): his Yamato forms 0x101 / 0x102, then back to footwork
static void flip_step(void* pl, int motion, float footwork_interp) {
    int& phase = at<int>(pl, 0x1504);
    if (phase == 0) {
        clear_speed(pl);
        api->players->set_motion(pl, motion, 4, 3.0f, 0.0f, 1.0f);
        ++phase;
    } else if (phase == 1 && at<uint8_t>(pl, 0x2A54) == 1) {
        api->players->set_action_footwork(pl, footwork_interp, 1);
    }
}
static void __fastcall flipped(void* pl, void*) { flip_step(pl, 0x101, 9.0f); }
static void __fastcall flip(void* pl, void*) { flip_step(pl, 0x102, 10.0f); }

// ---- the tricks (V3 M3, Vibed/Vergil/v3_moves.md "M3 design"; SE uPlayerVergil::moveAct_AirTrick_*) ----
// Changes from SE (the user, decision 4): the air trick needs no summoned sword stuck in the target; Trick Down needs no
// Devil Trigger and is on lock-on + back + trick (style), not on a buffered jump in DT.
// DX9 uPlayer fields (Dante layout): mDeltaTime +0x10, mPos +0x30, mVel.y +0xEC4, mAcc.y +0xED4, mMoveVel +0x1E1C,
// mMoveAcc +0x1E20, mActLimit +0x1550 (bit 0: snap to the ground), mAtckId +0x1564, mRotate target / now +0x170C /
// +0x1710, mBtnOn / mBtnTrg +0x140C / +0x1410 (0x10 lock-on held, 0x200 style), stick +0x1424 direction code (0 = at rest; 1 / 2 / 4 / 8 = up / down /
// left / right on the pad) / +0x1420 world yaw, mYoyakuAtckId +0x1760, motion frame +0x348, cancel windows mMotCncl[8] +0x30C0 (0x2C each, mStat +4), the
// cancel gate +0x1F50.
namespace pf {
constexpr uintptr_t kDelta = 0x10, kPos = 0x30, kVelY = 0xEC4, kAccY = 0xED4, kMoveVel = 0x1E1C, kMoveAcc = 0x1E20,
                    kActLimit = 0x1550, kAction = 0x14F0, kPhase = 0x1504, kAtckId = 0x1564, kRotTarget = 0x170C,
                    kRotNow = 0x1710, kBtnOn = 0x140C, kBtnTrg = 0x1410, kStickDir = 0x1424, kStickYaw = 0x1420, kJumpAng = 0x16C0,
                    kYoyaku = 0x1760, kFrame = 0x348, kFrameEnd = 0x2A54, kMotCncl = 0x30C0, kCancelGate = 0x1F50;
}

// SE's LMT event windows per motion (group 2: free0 0x12, free2 0x14, motion speed 0x15 / 0x16, the Judgement Cut's
// 0x18-0x1A), which DX9 LMTs don't carry: src/se_events.inc, made by tools/make_se_events.py from Albam's dump.
struct SeWindow { uint16_t motion; uint8_t bit; uint16_t work; uint16_t from, to; };
static const SeWindow kSeWindows[] = {
#include "se_events.inc"
};

// Ours, not SE's (the user, 2026-12-04): Judgement Cut chains, DMC5's triple cut without its limit. Every cut motion
// gets a just frame (0x18, work = the just window, SE's DSlash_Tame_JustFrame 4) where it opens its cancels, then
// "release allowed" (0x19) and "charging allowed" (0x1A) to its end: hold melee through a cut and release on the just
// frame for a perfect (just-release) cut, later for a normal one; each cut opens the window again.
static const SeWindow kCutChain[] = {
    {0x116, 0x18, 4, 4, 5},   {0x116, 0x19, 0, 5, 62},   {0x115, 0x1A, 0, 0, 25},  {0x116, 0x1A, 0, 0, 62},
    {0x126, 0x18, 4, 60, 61}, {0x126, 0x19, 0, 61, 73},  {0x126, 0x1A, 0, 0, 73},
    {0x119, 0x18, 4, 17, 18}, {0x119, 0x19, 0, 18, 43},  {0x118, 0x1A, 0, 0, 22},  {0x119, 0x1A, 0, 0, 43},
    {0x127, 0x18, 4, 60, 61}, {0x127, 0x19, 0, 61, 65},  {0x127, 0x1A, 0, 0, 65},
};

// Ours (the user, 2026-12-04: "trick up, trick down and side tricks should be cancellable by jdc"): every trick motion
// allows charging and releasing a Judgement Cut over its whole length, warps included (SE: the warps none, Trick Up its
// first 10 frames, Trick Down's landing from 10, Trick Side's end 20-40, the air trick's air arrival 28-42); with
// ds_trick a press and release is enough (no 90-frame charge), as in an attack.
static const SeWindow kTrickJdc[] = {
    {0x500, 0x19, 0, 0, 999}, {0x501, 0x19, 0, 0, 999}, {0x502, 0x19, 0, 0, 999}, {0x504, 0x19, 0, 0, 999},
    {0x505, 0x19, 0, 0, 999}, {0x506, 0x19, 0, 0, 999}, {0x507, 0x19, 0, 0, 999}, {0x508, 0x19, 0, 0, 999},
    {0x509, 0x19, 0, 0, 999}, {0x50A, 0x19, 0, 0, 999}, {0x50F, 0x19, 0, 0, 999},
    {0x500, 0x1A, 0, 0, 999}, {0x501, 0x1A, 0, 0, 999}, {0x502, 0x1A, 0, 0, 999}, {0x504, 0x1A, 0, 0, 999},
    {0x505, 0x1A, 0, 0, 999}, {0x506, 0x1A, 0, 0, 999}, {0x507, 0x1A, 0, 0, 999}, {0x508, 0x1A, 0, 0, 999},
    {0x509, 0x1A, 0, 0, 999}, {0x50A, 0x1A, 0, 0, 999}, {0x50F, 0x1A, 0, 0, 999},
};

// the window of `bit` on `motion` that holds `frame` (or, with `from_frame`, any frame in (from_frame, frame])
static const SeWindow* se_window(uint32_t motion, uint8_t bit, float frame, float from_frame = -1.0f) {
    auto in = [&](const SeWindow& w) {
        return w.motion == (motion & 0xFFFF) && w.bit == bit &&
               (from_frame < 0.0f ? frame >= w.from && frame < w.to : frame >= w.from && from_frame < w.to);
    };
    for (const SeWindow& w : kSeWindows) if (in(w)) return &w;
    for (const SeWindow& w : kCutChain) if (in(w)) return &w;
    for (const SeWindow& w : kTrickJdc) if (in(w)) return &w;
    return nullptr;
}
static int se_work(uint32_t motion, uint8_t bit) {   // the bit's work value on the motion (MtSequence work[bit])
    for (const SeWindow& w : kSeWindows) if (w.motion == (motion & 0xFFFF) && w.bit == bit) return w.work;
    for (const SeWindow& w : kCutChain) if (w.motion == (motion & 0xFFFF) && w.bit == bit) return w.work;
    return 0;
}
static float se_begin(uint32_t motion, uint8_t bit) {   // uModel::Motion::getSequenceBeginFrame, -1 = none
    for (const SeWindow& w : kSeWindows) if (w.motion == (motion & 0xFFFF) && w.bit == bit) return w.from;
    for (const SeWindow& w : kCutChain) if (w.motion == (motion & 0xFFFF) && w.bit == bit) return w.from;
    return -1.0f;
}

// rPlayerParamVergil::mAirTrick (SE chartbl\pl030param; Vibed/RE/pl030param_fields.json), as constants for now
namespace trick {
constexpr float kWarpFrame = 5.0f, kNextWait = 1.0f, kGroundY = 200.0f, kOffsetY = -150.0f, kOffsetZAir = 85.0f,
                kLimitFrame = 20.0f;
constexpr float kUpRange = 270.0f, kUpFrame = 2.0f, kUpStickMove = 30.0f, kUpAfterSpeedY = 18.0f, kUpAfterGravity = -0.1f;
constexpr float kDownGRange = 180.0f, kDownGFrame = 3.0f, kDownGSpeedMag = 0.88f;
constexpr float kDownARange = 60.0f, kDownAFrame = 3.0f, kDownASpeedY = -120.0f, kDownASpeedMag = 0.6f;
constexpr float kSideRange = 100.0f, kSideFrame = 3.0f, kSideSpeedMag = 0.9f, kSideMoveRot = 75.0f;
constexpr float kTurnStart = 0.34906587f, kTurnLockOn = 0.41887903f;   // cRotateCtrl::request / setLockOnTargetAngle
// his trick motions (bank 5, pl030_02); their free0 / speed frames are SE's events (kSeWindows)
constexpr int kAirStart = 0x500, kAirLand = 0x501, kAirAir = 0x502, kDownG = 0x504, kDownA = 0x505, kDownLand = 0x506,
              kUp = 0x50F, kSideL = 0x507, kSideR = 0x508, kSideEndL = 0x509, kSideEndR = 0x50A;
// his rows' ids (SE's; Trick Down and Trick Side have no row in SE: 87 / 88 are ours) and actions (SE's numbers, his own
// action table)
constexpr uint32_t kIdAirTrick = 82, kIdTrickUp = 86, kIdTrickDown = 87, kIdTrickSide = 88;
constexpr int kActAirTrick = 36, kActTrickUp = 39, kActTrickSide = 40, kActDownGround = 41, kActDownAir = 42;
}

// DX9 uPlayer fields the SE helpers below write (Vibed/Vergil/se_physics.md "field map")
namespace pf2 {
constexpr uintptr_t kActStat = 0x1554, kAtckIdOld = 0x1568, kRotIsMove = 0x1708, kRotMax = 0x1714, kJumpAtckCnt = 0x1E7D,
                    kWJumpCnt = 0x1E7E, kMotionWord = 0x28A8, kPlParam = 0x1E9C;
}

static VergilFields* fields_of(void* pl) { return static_cast<VergilFields*>(api->players->class_fields(pl)); }
static float delta(void* pl) { return at<float>(pl, pf::kDelta); }
static void face(void* pl, float yaw) { at<float>(pl, pf::kRotTarget) = yaw; at<float>(pl, pf::kRotNow) = yaw; }
static float frame(void* pl) { return at<float>(pl, pf::kFrame); }
static bool motion_end(void* pl) { return at<uint8_t>(pl, pf::kFrameEnd) == 1; }
static uint32_t motion_word(void* pl) { return at<uint32_t>(pl, pf2::kMotionWord) & 0xFFFF; }

static float rad_clamp(float a) {
    while (a > 3.14159265f) a -= 6.28318531f;
    while (a < -3.14159265f) a += 6.28318531f;
    return a;
}
static float back_yaw(void* pl) { return rad_clamp(at<float>(pl, pf::kRotNow) + 3.14159265f); }   // cRotateCtrl::getInverse

// SE's mIsCancelCehckEnable = 1: the motion's cancel windows may start moves. The windows themselves are SE's, from his
// cancel table (nativePC\chartbl\pl030.bin, tools\make_chartbl.py: scripts built from SE's LMT events for the trick and
// Judgement Cut motions)
static void open_cancels(void* pl) {
    at<uint8_t>(pl, pf::kCancelGate) = 1;
}

// uPlayer::setJumpStat / setLandStat (inlined in DX9): the ground snap (mActLimit bit 0) and stand / jump (mActStat 1 / 2)
static void set_jump_stat(void* pl, bool set_ang) {
    at<uint32_t>(pl, pf::kActLimit) &= ~1u;
    uint32_t& s = at<uint32_t>(pl, pf2::kActStat);
    s = (s & ~3u) | 2;
    if (set_ang) at<float>(pl, pf::kJumpAng) = at<float>(pl, pf::kRotTarget);
}
static void set_land_stat(void* pl, bool fall_check) {
    uint32_t& s = at<uint32_t>(pl, pf2::kActStat);
    s = (s & ~3u) | 1;
    uint32_t& l = at<uint32_t>(pl, pf::kActLimit);
    l = fall_check ? l | 1u : l & ~1u;
}
// the ground snap, every tick of a ground move (vanilla ground attacks set it; Vibed/RE/player_move_pipeline.md)
static void snap(void* pl) { at<uint32_t>(pl, pf::kActLimit) |= 1u; }
// cRotateCtrl::request (DX9 0x458210): turn toward `yaw` at most `max` radians a tick (the rotate update steps mNow)
static void rotate_request(void* pl, float yaw, float max) {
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
static bool lockon_yaw(void* pl, float* yaw) {
    float t[3];
    if (!api->players->lockon_target(pl, t)) return false;
    *yaw = api->players->target_angle(pl, t);
    return true;
}
// pl_param[94]: the fall gravity (-1.5), what setActionFall's 1000000 stands for
static float fall_gravity(void* pl) {
    const uintptr_t data = at<uintptr_t>(pl, pf2::kPlParam);
    return data ? *reinterpret_cast<const float*>(data + 376) : -1.5f;
}
// SE motion-speed events (group 2 0x15 / 0x16: setSpeedMotionSeq(work / 100) on every controller, held until set again;
// 0x16 wins) on the motion playing now, for the motions of the plugin's coded moves
static void se_speed(void* pl) {
    const uint32_t m = motion_word(pl);
    const float fr = frame(pl);
    const SeWindow* w = se_window(m, 0x16, fr);
    if (!w) w = se_window(m, 0x15, fr);
    if (w) api->players->set_motion_speed(pl, w->work / 100.0f);
}
// free0 of the motion playing now, seen over the frames played since last tick (a fast motion can step over a frame)
static int se_free0(void* pl, VergilFields* f) {
    const float fr = frame(pl), prev = f->cut_prev_frame;
    const SeWindow* w = se_window(motion_word(pl), 0x12, fr, prev < fr ? prev : -0.001f);
    return w ? w->work : 0;
}

// cAirTrickCtrl::updateTargetPos: the arrival point. The side offset is fixed on the first call with mGround = 0 (SE's
// beginAction clears it first), so it is always OffsetZAir: 100 + 85 cm short of the target, 150 cm below its point.
static void trick_point(void* pl, VergilFields* f, bool first, float out[3]) {
    float t[3];
    if (api->players->lockon_target(pl, t) == f->trick_target && f->trick_target) std::memcpy(f->trick_point, t, 12);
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
static void air_trick(void* pl) {   // action 36, SE moveAct_AirTrick_Normal 0x4D2530
    VergilFields* f = fields_of(pl);
    int& phase = at<int>(pl, pf::kPhase);
    se_speed(pl);
    float pt[3];
    switch (phase) {
    case 0: {
        api->players->set_motion(pl, trick::kAirStart, 4, 3.0f, 0.0f, 1.0f);
        at<uint32_t>(pl, pf::kAtckId) = 0;
        f->trick_target = api->players->lockon_target(pl, f->trick_point);
        if (!f->trick_target) { api->players->set_action_footwork(pl, 10.0f, 1); return; }
        trick_point(pl, f, true, pt);
        f->trick_yaw = api->players->target_angle(pl, f->trick_point);
        rotate_request(pl, f->trick_yaw, trick::kTurnStart);
        at<float>(pl, pf::kJumpAng) = f->trick_yaw;
        clear_speed(pl);
        set_jump_stat(pl, false);
        at<uint8_t>(pl, pf2::kJumpAtckCnt) = 0;   // initJumpBegin(JUMP_NORM_BEGIN): a new air time
        at<uint8_t>(pl, pf2::kWJumpCnt) = 0;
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
        ++phase;
        return;
    }
    case 2: {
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

static void trick_up(void* pl) {   // action 39, SE moveAct_AirTrick_TrickUp 0x4D1380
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

// Trick Down: a backward warp-step on the ground (41), a drop with a step back in the air (42)
static void trick_down(void* pl, bool ground) {   // SE moveAct_AirTrick_TrickDownGround 0x4D1B00 / TrickDownAir 0x4D1CF0
    VergilFields* f = fields_of(pl);
    int& phase = at<int>(pl, pf::kPhase);
    se_speed(pl);
    switch (phase) {
    case 0:
        if (ground) snap(pl);
        else set_jump_stat(pl, false);
        clear_speed(pl);
        at<uint32_t>(pl, pf::kAtckId) = 0;
        f->clear_on_action = 1;   // SE mSetActionClearSpeed: a cancel out of it starts at zero speed
        api->players->set_motion(pl, ground ? trick::kDownG : trick::kDownA, 5, 3.0f, 0.0f, 1.0f);
        f->cut_prev_frame = 0.0f;
        ++phase;
        return;
    case 1: {
        if (ground) snap(pl);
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
        bool to_land;
        if (ground) {
            snap(pl);
            api->players->move_ground(pl, back_yaw(pl));
            f->timer0 -= delta(pl);
            to_land = f->timer0 < 0.0f;
        } else {
            api->players->calc_speed_xz(pl, back_yaw(pl));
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
// height, then the air trick's air arrival (0x502, its windows open at once) with the slide easing off as on the ground
// and no gravity, as the air trick hangs, then the fall; until 2026-12-04 he dropped into the fall right after the warp).
static void trick_side(void* pl) {
    VergilFields* f = fields_of(pl);
    int& phase = at<int>(pl, pf::kPhase);
    const bool right = f->trick_right != 0, air = f->trick_side_air != 0;
    se_speed(pl);
    switch (phase) {
    case 0: {
        if (air) set_jump_stat(pl, false);
        else snap(pl);
        f->clear_on_action = air ? 0 : 1;
        clear_speed(pl);
        at<uint32_t>(pl, pf::kAtckId) = 0;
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
        if (air) api->players->set_motion(pl, trick::kAirAir, 4, 3.0f, 0.0f, 1.0f);
        else {
            set_land_stat(pl, true);
            api->players->set_motion(pl, right ? trick::kSideEndR : trick::kSideEndL, 5, 0.0f, 0.0f, 1.0f);
        }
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
            if (!motion_end(pl)) return;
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
// from +z toward +x, and +x is his left when he faces +z.
static int stick_side(void* pl) {
    if (!at<uint8_t>(pl, pf::kStickDir)) return 0;   // stick at rest
    const float d = rad_clamp(at<float>(pl, pf::kStickYaw) - at<float>(pl, pf::kRotNow));
    const float a = std::fabs(d);
    if (a < 0.785398f || a > 2.356194f) return 0;
    return d > 0.0f ? 1 : -1;
}

// ---- Judgement Cut (V3 M4; SE uPlayerVergil::cDSlashCtrl, moveAtck_Yamato_(Air_)D_Slash_*, uPlVergilShell_DSlash) ----
// SE drives the charge with LMT event group 2, which DX9 LMTs lack: src/se_events.inc (tools/make_se_events.py) has the
// windows per motion. Every attack motion has one just frame (0x18, work = the just window in frames) and then
// "release allowed" (0x19); 0x1A = charging allowed. Hold melee through an attack and release after its just frame: the
// cut (14 ground / 20 air); still holding at the just frame opens `work` frames for the just release (17 / 23), and a
// release 1 frame early is buffered. Outside an attack (idle) a release needs 90 frames of charge. The cut spawns hits
// while its motion's free0 (0x12) is on: each is a sphere at the target (Lv1: 100 cm) hitting at 10 / 15 frames (entry
// 0, Collision\pl030Shl) and 20 (the finisher, entry 3), as uPlVergilShell_DSlash with LoopColCount 2. Not ported yet:
// Concentration levels (V6: Lv2 / Lv3 = 250 / 420 cm, entries 1-2 / 4-5), SE's last-attacked target without a lock-on,
// the charge / cut effects and sounds (effects later), the air cuts' rise per air attack (mJumpAtckCnt).
namespace ds {
constexpr float kTameSeqBegin = 25.0f, kJustReserve = 1.0f, kJustFrame = 4.0f, kTameLoop = 90.0f, kJustInterval = 60.0f;
constexpr int kChainHold = 10;   // ours: ticks melee must be held at a cut's just frame for the chain (no mashing)
constexpr float kMaxDistance = 2000.0f, kOffsetY = 150.0f, kOffsetZ = 500.0f;
constexpr float kBeginCol = 10.0f, kLoopCol = 5.0f, kRadiusLv1 = 100.0f;
constexpr int kLoopColCount = 2;
constexpr float kAirSpeedY = 6.0f, kAirGravity = -0.2f, kAirJrSpeedY = 4.0f, kAirJrGravity = -0.1f;
constexpr float kAirComboAddSpeedY = -0.3f;          // mYamato.AirComboLoop_AddSpeedY
constexpr int kCut1Count = 4, kJrCount = 0;          // DSlash1_Count / DSlashJR_Count: added to the air attack count
constexpr uintptr_t kJumpAtckCnt = 0x1E7D;           // mJumpAtckCnt (DX9 byte)
constexpr uint32_t kIdCut = 14, kIdCutJr = 17, kIdAirCut = 20, kIdAirCutJr = 23;
constexpr int kMotStart = 0x114, kMotCut = 0x115, kMotEnd = 0x116, kMotAirStart = 0x117, kMotAirCut = 0x118,
              kMotAirEnd = 0x119, kMotJr = 0x126, kMotAirJr = 0x127;
constexpr uintptr_t kMotion = 0x28A8, kBtnRel = 0x1414;
constexpr uint32_t kMelee = 0x1;
}

static void ds_reset(VergilFields* f) {
    f->ds_update = f->ds_set_action = f->ds_just_release = f->ds_just_reserve = 0;
    f->ds_enable_seq = 0;
    f->ds_just_right = 1;
    f->ds_just_time = f->ds_tame_time = f->ds_tame_window = 0.0f;
}
static void ds_post_set_action_atck(VergilFields* f) {   // cDSlashCtrl::postSetActionAtck
    ds_reset(f);
    f->ds_enable_seq = 1;
    f->ds_tame_window = ds::kTameSeqBegin;
}

static bool is_trick_action(uint32_t a) {
    return a == (uint32_t)trick::kActAirTrick || a == (uint32_t)trick::kActTrickUp || a == (uint32_t)trick::kActTrickSide ||
           a == (uint32_t)trick::kActDownGround || a == (uint32_t)trick::kActDownAir;
}
static bool is_cut_id(uint32_t id) { return id == ds::kIdCut || id == ds::kIdCutJr || id == ds::kIdAirCut || id == ds::kIdAirCutJr; }

// cDSlashCtrl::update 0x4ED6F0, once a tick
static void ds_update(void* pl, VergilFields* f) {
    const uint32_t motion = at<uint32_t>(pl, ds::kMotion) & 0xFFFF;
    const uint32_t action = at<uint32_t>(pl, pf::kAction), atck = at<uint32_t>(pl, pf::kAtckId);
    const float fr = frame(pl), rate = delta(pl);
    // ours: the chain (kCutChain). A cut starts with melee released (the release fired it), so its charge begins with a
    // new press: no 25-frame wait, and the ticks without melee don't reset it
    const bool cut = action == 12 && is_cut_id(atck);
    if (action == 12 && (f->ds_action != 12 || atck != f->ds_atck_id)) {
        ds_post_set_action_atck(f);
        if (cut) f->ds_tame_window = 0.0f;
    }
    // ours: a trick starts the charge as an attack does (kTrickJdc); its own fall (Trick Up's, the air tricks' ends)
    // keeps it, anything else ends it
    if (action != f->ds_action) {
        if (is_trick_action(action)) {
            ds_post_set_action_atck(f);
            f->ds_tame_window = 0.0f;
            f->ds_trick = 1;
        } else if (!(action == 11 && f->ds_trick)) {
            f->ds_trick = 0;
        }
    }
    const bool keep = cut || f->ds_trick;   // a cut / a trick starts with melee up: ticks without it keep the charge
    if (motion != f->ds_motion) {   // postSetMotion: the just-release buffer before the motion's just frame
        f->ds_reserve_end = se_begin(motion, 0x18);
        f->ds_reserve_srt = f->ds_reserve_end - ds::kJustReserve;
        if (f->ds_reserve_srt < 0.0f) f->ds_reserve_srt = f->ds_reserve_end = 9999.0f;
        f->ds_prev_frame = -0.001f;
    }
    f->ds_motion = motion;
    f->ds_atck_id = atck;
    f->ds_action = action;
    // the release: this tick's release flag, or held last tick and not now (slot 153 doesn't run in a hit stop, and the
    // release flag lasts one tick: a release made during the cut's own hit stop was lost)
    const bool held = (at<uint32_t>(pl, pf::kBtnOn) & ds::kMelee) != 0;
    const bool released = (at<uint32_t>(pl, ds::kBtnRel) & ds::kMelee) || (f->ds_held && !held);
    f->ds_held = held;
    const int hold_before = f->ds_hold;   // the hold a release ends
    f->ds_hold = held ? (uint8_t)(f->ds_hold < 255 ? f->ds_hold + 1 : 255) : 0;
    const bool held_long = (held ? f->ds_hold : hold_before) >= ds::kChainHold;
    // the just frame over every frame played since last tick: the just cuts play at 3.5x / 2.85x, which stepped over
    // their one-frame window
    const float prev = f->ds_prev_frame < fr ? f->ds_prev_frame : -0.001f;
    f->ds_prev_frame = fr;
    const bool just = se_window(motion, 0x18, fr, prev) != nullptr, normal = se_window(motion, 0x19, fr) != nullptr,
               charge = se_window(motion, 0x1A, fr) != nullptr;
    const bool in_reserve = fr >= f->ds_reserve_srt && f->ds_reserve_end >= fr;
    f->ds_update = charge || normal || just || in_reserve;
    auto down = [rate](float& t) { t = t - rate < 0.0f ? 0.0f : t - rate; };
    down(f->ds_tame_window);
    down(f->ds_just_time);
    down(f->ds_interval);
    if (f->ds_just_reserve && just) {   // the buffered early release, at the just frame
        f->ds_tame_time = 0.0f;
        f->ds_set_action = f->ds_just_release = 1;
        f->ds_just_reserve = f->ds_enable_seq = 0;
    }
    if (!f->ds_update) {
        if (!f->ds_enable_seq && f->ds_no_reset <= 0.0f) ds_reset(f);
        down(f->ds_no_reset);
        return;
    }
    if (held) {
        int jf = se_work(motion, 0x18);
        if (!jf) jf = (int)ds::kJustFrame;
        f->ds_tame_time += rate;
        if (!f->ds_enable_seq) {
            if (!f->ds_just_right || f->ds_tame_time < ds::kTameLoop || f->ds_interval > 0.0f) return;
            f->ds_just_time = (float)jf;
            f->ds_just_right = 0;
            f->ds_interval = ds::kJustInterval;
            return;
        }
        if (just) {
            if (cut && !held_long) {   // a press too short (mashing): no chain from this cut
                f->ds_enable_seq = 0;
                f->ds_tame_time = 0.0f;
                return;
            }
            f->ds_enable_seq = 0;
            f->ds_tame_time = ds::kTameLoop;
            f->ds_just_time = (float)jf;
            f->ds_just_right = 0;
            f->ds_interval = ds::kJustInterval;
            return;
        }
        if (action != 12 && !f->ds_trick) f->ds_enable_seq = 0;
        return;
    }
    if (f->ds_tame_window > 0.0f || f->ds_just_reserve) return;
    if (!released) { if (!keep) ds_reset(f); return; }
    bool set = false, jr = false;
    if (f->ds_enable_seq) {
        // in a cut the chain needs melee held at its just frame (the branch above): a release with the sequence still
        // on is a press made after it, which mashing turned into endless cuts (2026-12-04); only the just frame itself
        if ((just && (!cut || held_long)) || (normal && !cut)) { set = true; jr = just; }
    } else if (f->ds_tame_time >= ds::kTameLoop) {
        set = normal || just;
    }
    if (f->ds_just_time > 0.0f) jr = true;
    f->ds_set_action = set;
    f->ds_just_release = jr;
    if (set || fr < f->ds_reserve_srt || f->ds_reserve_end < fr) {
        if (set || !keep) f->ds_enable_seq = 0;   // a cut's / trick's early tap leaves the chance open for the next press
        f->ds_tame_time = 0.0f;
    }
    else f->ds_just_reserve = 1;
}

// uPlVergilShell_DSlash::calcPos 0x511370: the cut lands on the lock-on target, else on the enemies he hit last (SE: when
// the cut came from a run or an attack), each only within DSlash_MaxDistance (2000 cm) of him, at its centre; with none
// of them 5 m ahead
static bool alive_enemy(void* u) { return u && api->game->in_moveline(u, 15); }
static bool within(void* pl, const float* q, bool limit = true) {
    if (!limit) return true;
    const float* p = &at<float>(pl, pf::kPos);
    const float dx = q[0] - p[0], dy = q[1] - p[1], dz = q[2] - p[2];
    return dx * dx + dy * dy + dz * dz <= ds::kMaxDistance * ds::kMaxDistance;
}
static void* cut_target(void* pl, VergilFields* f, float out[3], bool limit = true) {
    float t[3];
    if (void* u = api->players->lockon_target(pl, t)) {   // SE: the air cuts take the lock-on at any distance
        if (alive_enemy(u)) api->game->center(u, t);
        if (within(pl, t, limit)) { std::memcpy(out, t, 12); return u; }
    }
    for (void* u : f->last_hit) {
        if (!alive_enemy(u)) continue;
        api->game->center(u, t);
        if (within(pl, t)) { std::memcpy(out, t, 12); return u; }
    }
    return nullptr;
}

// the cut's hits: uPlVergilShell_DSlash at the target (or ahead of him), hitting at 10 / 15 / 20 frames
static void cut_spawn(void* pl, VergilFields* f, bool just) {
    for (VergilFields::CutHit& h : f->cut_hits) {
        if (h.active) continue;
        if (f->ds_target && api->game->in_moveline(f->ds_target, 15)) api->game->center(f->ds_target, f->ds_target_pos);
        if (f->ds_target) std::memcpy(h.pos, f->ds_target_pos, 12);
        else {
            const float* p = &at<float>(pl, pf::kPos);
            const float yaw = at<float>(pl, pf::kRotNow);
            h.pos[0] = p[0] + std::sin(yaw) * ds::kOffsetZ;
            h.pos[1] = p[1] + ds::kOffsetY;
            h.pos[2] = p[2] + std::cos(yaw) * ds::kOffsetZ;
        }
        h.age = 0.0f;
        h.hits = 0;
        h.just = just;
        h.active = 1;
        return;
    }
}
static void cut_hits_update(void* pl, VergilFields* f) {
    static bool warned = false;
    for (VergilFields::CutHit& h : f->cut_hits) {
        if (!h.active) continue;
        h.age += delta(pl);
        const int total = ds::kLoopColCount + 1;
        if (h.hits < total && h.age >= ds::kBeginCol + ds::kLoopCol * h.hits) {
            const bool last = h.hits == total - 1;
            if (!api->players->attack_sphere(pl, h.pos, ds::kRadiusLv1, "Collision\\pl030Shl", last ? 3 : 0, ds::kLoopCol)) {
                // no shell file: his body's Judgement Cut entries (YAMATO-JIGEN / -JIGEN-JR)
                api->players->attack_sphere(pl, h.pos, ds::kRadiusLv1, "Collision\\pl030", h.just ? 35 : 33, ds::kLoopCol);
                if (!warned) { warned = true; api->log(self, DMC4_LOG_WARN, "Collision\\pl030Shl.atk didn't load: the cut uses pl030.atk"); }
            }
            ++h.hits;
        }
        if (h.hits >= total && h.age >= ds::kBeginCol + ds::kLoopCol * total) h.active = 0;
    }
}

// moveAtck_Yamato_Air_D_Slash_Fall: drift along the jump direction; the fall gravity from free2 on (0x119 frame 2);
// setActionLand when he touches the ground falling
static void cut_air_fall(void* pl, VergilFields* f, float fr, float prev) {
    api->players->calc_speed_xz(pl, at<float>(pl, pf::kJumpAng));
    if (!f->ds_free2 && se_window(motion_word(pl), 0x14, fr, prev < fr ? prev : -0.001f)) {
        f->ds_free2 = 1;
        at<float>(pl, pf::kAccY) = fall_gravity(pl);
    }
    if (at<float>(pl, pf::kVelY) <= 0.0f && api->players->is_land(pl)) api->players->set_action_land(pl);
}

// the cut (ids 14 / 17 / 20 / 23, add_move ticks; SE moveAtck_Yamato_D_Slash_0 / _0_JR / Air_D_Slash_0 / _0_JR)
static void cut_tick(void* pl, uint32_t id) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    const bool air = id == ds::kIdAirCut || id == ds::kIdAirCutJr, just = id == ds::kIdCutJr || id == ds::kIdAirCutJr;
    const float fr = frame(pl);
    const float prev = f->cut_prev_frame;
    f->cut_prev_frame = fr;
    if (phase) se_speed(pl);   // 0x114 2x then 5x, 0x117 0.19x, 0x126 3.5x, 0x127 2.85x
    if (!air) snap(pl);
    switch (phase) {
    case 0: {
        const int motion = just ? (air ? ds::kMotAirJr : ds::kMotJr) : (air ? ds::kMotAirStart : ds::kMotStart);
        if (air) at<uint32_t>(pl, pf::kActLimit) &= ~1u;
        api->players->set_motion(pl, motion, 0, 3.0f, 0.0f, just ? 2.0f : 1.0f);   // SE's speed events then rule
        if (id != ds::kIdCutJr) api->players->request_motion_attr(pl, 0, 4);
        if (id == ds::kIdAirCutJr) api->players->request_motion_attr(pl, 0, 1);   // no root translation
        f->ds_target = cut_target(pl, f, f->ds_target_pos, !air);
        // SE turns toward the target 24 degrees a tick (the just cut at once); after a Rapid Slash without lock-on he
        // turns round
        if (f->ds_target) rotate_request(pl, api->players->target_angle(pl, f->ds_target_pos), id == ds::kIdCutJr ? 3.14159265f : trick::kTurnLockOn);
        const uint32_t old = at<uint32_t>(pl, pf2::kAtckIdOld);
        if (!air && (old == 28 || old == 29) && !api->players->lockon_target(pl, nullptr)) face(pl, back_yaw(pl));
        f->ds_free2 = 0;
        if (air) {   // SE: clearSpd, the rise (+ AirComboLoop_AddSpeedY per air attack), setInertiaMove, addJumpAtckCnt
            clear_speed(pl);
            uint8_t& count = at<uint8_t>(pl, ds::kJumpAtckCnt);   // setActionAtck already counted this attack
            at<float>(pl, pf::kVelY) = just ? ds::kAirJrSpeedY : ds::kAirSpeedY + (float)(count - 1) * ds::kAirComboAddSpeedY;
            at<float>(pl, pf::kAccY) = just ? ds::kAirJrGravity : ds::kAirGravity;
            api->players->set_inertia_move(pl);   // keeps x 0.2 (first air attack) / x 0.9 of his speed, clamped
            const int add = ds::kCut1Count;   // SE's just cut adds DSlash1_Count too (0x4DD5E4 reads it)
            count = (uint8_t)(count + add > 50 ? 50 : count + add);
        }
        f->cut_timer = 0.0f;
        f->cut_count = 0;
        f->cut_prev_frame = 0.0f;
        open_cancels(pl);   // SE: mIsCancelCehckEnable = 1 (the windows are the motions' SE ones)
        phase = just ? 10 : 1;
        return;
    }
    case 1:
        if (air) cut_air_fall(pl, f, fr, prev);
        if (!motion_end(pl)) return;
        api->players->set_motion(pl, air ? ds::kMotAirCut : ds::kMotCut, 0, 3.0f, 0.0f, 1.0f);
        f->cut_prev_frame = 0.0f;
        phase = 10;
        return;
    case 10: {
        if (air) cut_air_fall(pl, f, fr, prev);
        f->cut_timer -= delta(pl);
        const uint32_t motion = at<uint32_t>(pl, ds::kMotion);
        if (se_window(motion, 0x12, fr, prev < fr ? prev : -0.001f) && f->cut_timer <= 0.0f) {
            cut_spawn(pl, f, just);
            ++f->cut_count;
            f->cut_timer = 3.0f;
        }
        if (!motion_end(pl)) return;
        api->players->set_motion(pl, air ? ds::kMotAirEnd : ds::kMotEnd, 0, 3.0f, 0.0f, 1.0f);
        phase = 11;
        return;
    }
    case 11:
        if (air) cut_air_fall(pl, f, fr, prev);
        if (!motion_end(pl) || at<int>(pl, pf::kAction) != 12) return;   // landed: the land action took over
        if (air) api->players->set_action_fall(pl, 8, 20.0f, at<float>(pl, pf::kVelY), 1000000.0f);
        else api->players->set_action_footwork(pl, 10.0f, 1);
        return;
    }
}

// SE checkBeforeAction_DSlash: a released charge starts the cut (just release: 17 / 23)
static bool cut_begin(void* pl, VergilFields* f) {
    if (!f || !f->ds_set_action) return false;
    const bool land = api->players->is_land(pl) != 0;
    const uint32_t id = f->ds_just_release ? (land ? ds::kIdCutJr : ds::kIdAirCutJr) : (land ? ds::kIdCut : ds::kIdAirCut);
    ds_post_set_action_atck(f);   // clears the request (SE: setActionAtck's postSetActionAtck)
    f->ds_tame_window = 0.0f;     // the chain: no 25-frame wait (ds_update can't see a cut chained into the same id)
    api->players->set_action_atck(pl, id);
    return true;
}

// 153 moveActionLower: his trick actions; the rest is the base's (uPlayer's 0-34 inside it, Dante's 35-57)
static bool __fastcall move_action_lower(void* pl, void*) {
    if (VergilFields* f = fields_of(pl)) {
        f->trick_wait = f->trick_wait > delta(pl) ? f->trick_wait - delta(pl) : 0.0f;
        if (api->players->is_land(pl)) f->trick_up_count = 0;
        ds_update(pl, f);        // SE runs it in movePlayerBefore, every tick
        cut_hits_update(pl, f);
    }
    switch (at<int>(pl, pf::kAction)) {
    case trick::kActAirTrick: air_trick(pl); return true;
    case trick::kActTrickUp: trick_up(pl); return true;
    case trick::kActTrickSide: trick_side(pl); return true;
    case trick::kActDownGround: trick_down(pl, true); return true;
    case trick::kActDownAir: trick_down(pl, false); return true;
    }
    using Fn = bool(__fastcall*)(void*, void*);
    return reinterpret_cast<Fn>(api->players->base_slot(character, 153))(pl, nullptr);
}

// 110 checkAtckSub (SE 177): uPlayer's for the attack rows (attr 0-2); his trick rows (attr 4: lock-on held, 6: not)
// start their actions, as SE's (and Dante's style rows) do
static bool __fastcall check_atck_sub(void* pl, void*, uint32_t* row, uint32_t yoyaku) {
    using Fn = bool(__fastcall*)(void*, void*, uint32_t*, uint32_t);
    // ours (the chain): in a cut a melee press charges the next cut, so the melee rows (combo A) don't take it. SE's
    // cut ends buffer C_NORM0 from frame 0 and open it on the just frame: the press that should charge reserved combo A,
    // which then replaced the cut exactly when the chain's window came
    if (row[0] == 0 && at<int>(pl, pf::kAction) == 12 && is_cut_id(at<uint32_t>(pl, pf::kAtckId))) return false;
    if (reinterpret_cast<Fn>(api->players->player_slot(110))(pl, nullptr, row, yoyaku)) return true;
    const uint32_t attr = row[0];
    if (attr != 4 && attr != 6) return false;
    int reserved = at<uint32_t>(pl, pf::kYoyaku) == row[1];
    const bool style = (at<uint32_t>(pl, pf::kBtnTrg) & 0x200) != 0;
    const bool lockon = (at<uint32_t>(pl, pf::kBtnOn) & 0x10) != 0;
    if ((api->players->row_command(pl, row, &reserved) || !style) && !reserved) return false;
    if ((attr == 4) != lockon) return false;
    VergilFields* f = fields_of(pl);
    if (!f) return false;
    if (yoyaku && attr != 4) {   // SE buffers the attr 5 / 6 rows; the lock-on tricks start at once
        if (!at<uint32_t>(pl, pf::kYoyaku)) at<uint32_t>(pl, pf::kYoyaku) = row[1];
        return false;
    }
    switch (row[1]) {
    case trick::kIdTrickDown:
        at<uint32_t>(pl, pf::kAtckId) = trick::kIdTrickDown;
        api->players->set_action(pl, api->players->is_land(pl) ? trick::kActDownGround : trick::kActDownAir);
        return true;
    case trick::kIdTrickSide: {
        const int side = stick_side(pl);
        if (!side) return false;   // not sideways: the next rows (the air trick)
        f->trick_right = side < 0;
        f->trick_side_air = !api->players->is_land(pl);
        at<uint32_t>(pl, pf::kAtckId) = trick::kIdTrickSide;
        api->players->set_action(pl, trick::kActTrickSide);
        if (f->trick_side_air) at<uint32_t>(pl, pf::kActLimit) &= ~1u;   // its action word snaps to the ground
        return true;
    }
    case trick::kIdAirTrick:
        if (f->trick_wait > 0.0f || !api->players->lockon_target(pl, nullptr)) return false;
        at<uint32_t>(pl, pf::kAtckId) = trick::kIdAirTrick;
        api->players->set_action(pl, trick::kActAirTrick);
        return true;
    case trick::kIdTrickUp:
        if (f->trick_up_count > 0 || at<int>(pl, pf::kAction) == trick::kActAirTrick) return false;
        at<uint32_t>(pl, pf::kAtckId) = trick::kIdTrickUp;
        api->players->set_action(pl, trick::kActTrickUp);
        return true;
    }
    return false;
}

// 108 checkAtckEtcSub (SE 175): a row's etc condition. SE's base: 0 always, 1 in Devil Trigger (isDevilTrigger, DX9 slot
// 134). His own 2-19 need what isn't built yet (summoned swords V4, Force Edge's Round Trip V5, Concentration V6) and
// refuse, except 19 (the air trick: not while melee is pressed during an attack). Dante's 108 read etc 1 as one of his
// own conditions, so the DT Rapid Slash (row 29) played without DT (2026-12-04).
static bool __fastcall check_atck_etc(void* pl, void*, int id) {
    switch (id) {
    case 0: return true;
    case 1: {
        using Fn = bool(__fastcall*)(void*, void*);
        return reinterpret_cast<Fn>((*reinterpret_cast<uintptr_t**>(pl))[134])(pl, nullptr);
    }
    case 19: return at<int>(pl, pf::kAction) != 12 || !(at<uint32_t>(pl, pf::kBtnTrg) & 1);
    default: return false;
    }
}

// SE uPlayerVergil::actionTbl (0x1243AA0): his actions 35-46 (limit word, status word)
static const uint32_t kActions[12 * 2] = {
    0x1001, 1, 0x4000, 0, 0x4000, 0, 0x1001, 1, 0x4000, 2, 0x3801, 1,
    0x3801, 1, 0x4000, 2, 0x4000, 0, 0x1001, 1, 0x0C08, 2, 0x0C08, 2,
};

// his trick rows (kAtckDefTbl: attr, id, level, command kind, command, weapon, style, etc, as, cancel words x 5),
// added in this order: each goes to the front, so Trick Down (lock-on + back + style, command 8) is tried first, then
// Trick Side (lock-on + left / right + style: no command, check_atck_sub reads the stick), then the air trick (lock-on +
// style in any direction, no command, as SE's row: DX9's command 2 refused a forward stick). Windows as SE's: C_GUN,
// Trick Up C_JUMP.
static const uint32_t kTrickRows[4][14] = {
    {6, trick::kIdTrickUp, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 3, 3, 0x4000001, 0, 0, 0, 0},
    {4, trick::kIdAirTrick, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0x13, 3, 0x6000001, 0, 0, 0, 0},
    {4, trick::kIdTrickSide, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
    {4, trick::kIdTrickDown, 3, 1, 8, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
};

// 37 hitMessage (his attack hit something; Dante's 0x7BA2B0 sets the hit flag +0x14D95): notes the enemy for the
// Judgement Cut's target (SE cLastAttackCtrl::add), then Dante's. The other group's owner is at +0x98.
static void __fastcall hit_message(void* pl, void*, void* group, void* other) {
    if (VergilFields* f = fields_of(pl)) {
        void* u = other ? *reinterpret_cast<void**>(static_cast<char*>(other) + 0x98) : nullptr;
        if (alive_enemy(u) && f->last_hit[0] != u) {
            void* prev = u;
            for (void*& slot : f->last_hit) {   // to the front, the rest moved back, a duplicate dropped
                void* cur = slot;
                slot = prev;
                if (cur == u) break;
                prev = cur;
            }
        }
    }
    using Fn = void(__fastcall*)(void*, void*, void*, void*);
    reinterpret_cast<Fn>(api->players->base_slot(character, 37))(pl, nullptr, group, other);
}

// 102 setActionUpperBdy (every action change; setActionAtck runs it too): the base's, then SE's mSetActionClearSpeed
// (uPlayerSE::setActionUpperBdy): after Trick Side / Trick Down the next action starts with no velocity and no move speed
static void __fastcall set_action_upper(void* pl, void*, int action) {
    using Fn = void(__fastcall*)(void*, void*, int);
    reinterpret_cast<Fn>(api->players->base_slot(character, 102))(pl, nullptr, action);
    VergilFields* f = fields_of(pl);
    if (f && f->clear_on_action) {
        f->clear_on_action = 0;
        clear_speed(pl);
        at<float>(pl, pf::kMoveVel) = 0.0f;
    }
}

static const dmc4_player_slot kSlots[] = {
    {37, reinterpret_cast<void*>(&hit_message)},
    {102, reinterpret_cast<void*>(&set_action_upper)},
    {106, reinterpret_cast<void*>(&battle_footwork)}, {108, reinterpret_cast<void*>(&check_atck_etc)},
    {110, reinterpret_cast<void*>(&check_atck_sub)},
    {140, reinterpret_cast<void*>(&long_weapon_change)}, {142, reinterpret_cast<void*>(&wall_jump_begin)},
    {147, reinterpret_cast<void*>(&before_action)},   {150, reinterpret_cast<void*>(&jump_begin)},
    {153, reinterpret_cast<void*>(&move_action_lower)},
    {160, reinterpret_cast<void*>(&taunt)},           {164, reinterpret_cast<void*>(&flipped)},
    {166, reinterpret_cast<void*>(&flip)},
};

static bool play = false;     // the setting
static bool applied = true;   // set_player1 matches `play`
static int alive = 0;         // Vergil objects now
static uint32_t made = 0;     // made so far
// read on the game thread, shown in the panel
static int p1_character = -2;
static bool p1_fields_ok = false;

static void create(void* player, void* fields, void* user) {
    auto* f = static_cast<VergilFields*>(fields);
    f->tag = 'VRGL';
    f->serial = ++made;
    ++alive;
    char line[96];
    snprintf(line, sizeof line, "Vergil %u built at %p", f->serial, player);
    api->log(self, DMC4_LOG_INFO, line);
}

static void destroy(void* player, void* fields, void* user) {
    --alive;
    char line[96];
    snprintf(line, sizeof line, "Vergil %u destroyed (%p)", static_cast<VergilFields*>(fields)->serial, player);
    api->log(self, DMC4_LOG_INFO, line);
}

// His body's parts (uModel::mPartsDisp, player +0x13C; parts = the .mod's part numbers, SE's since Albam's conversion
// keeps them): SE uPlayerVergil::setupVergilModel 0x4F4780 sets every part on, then setBeowulfParts(Beowulf enabled):
// with the Yamato, parts 11-14 (the gauntlets) off and 0, 7, 15 on (setDevilWingParts' 4-6 only act in DT, on the DT
// model). Dante's setup clears 9 / 10 of the mask (0x7B498B, his own parts), so it's set after every unit ticked.
// Beowulf / Force Edge (V5) and DT (V6) will change it.
constexpr uint32_t kBodyPartsMask = 0xFFFF, kBodyPartsHuman = 0x87FF;
static void body_parts() {
    for (int i = 0; i < api->players->count(); ++i) {
        void* p = api->players->get(i);
        if (!p || !api->players->class_fields(p)) continue;
        uint32_t& disp = at<uint32_t>(p, 0x13C);
        disp = (disp & ~kBodyPartsMask) | kBodyPartsHuman;
    }
}

static void on_frame(void*) {
    if (!applied) {
        applied = true;
        api->players->set_player1(play ? character : -1);
    }
    body_parts();
    void* p1 = api->players->get(0);
    p1_character = p1 ? api->players->character_of(p1) : -2;
    auto* f = static_cast<VergilFields*>(p1 ? api->players->class_fields(p1) : nullptr);
    p1_fields_ok = f && f->tag == 'VRGL';
}

static void on_panel(void*) {
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(api->imgui_context()));
    if (ImGui::Checkbox("Play as Vergil", &play)) {
        api->config_set(self, "play", play ? "1" : "0");
        applied = false;
    }
    ImGui::TextDisabled("Player 1 of the rooms built from now on (enter a room or restart to see it).");
    ImGui::Text("Character %d, %d alive, %u made", character, alive, made);
    if (p1_character == -2) ImGui::TextDisabled("No player 1");
    else ImGui::Text("Player 1: %s%s", api->players->character_name(p1_character) ? api->players->character_name(p1_character) : "?",
                     p1_fields_ok ? " (his memory is in place)" : "");
}

DMC4_PLUGIN_ABI_EXPORT()

DMC4_PLUGIN_EXPORT int dmc4_plugin_init(const dmc4_api* a, dmc4_plugin* s, dmc4_plugin_info* info) {
    api = a;
    self = s;
    info->name = "Vergil";
    info->version = "0.4 (V3 M4: Judgement Cut)";
    info->author = "dmc4_hook";
    info->description = "SE Vergil as a player class: Dante's class with his own files, motions and movement slots.";
    if (api->version < 13) {
        api->log(self, DMC4_LOG_ERROR, "needs plugin API 13 (player classes, motions, move helpers, coded attacks)");
        return 1;
    }

    dmc4_player_class cls = {};
    cls.size = sizeof cls;
    cls.name = "Vergil";
    cls.file = "pl030";
    cls.base = DMC4_CHAR_DANTE;
    cls.extra_size = sizeof(VergilFields);
    cls.flags = DMC4_CLASS_OWN_MOVES;   // none of Dante's attacks: his own come with V3 M2-M4
    cls.slots = kSlots;
    cls.actions = kActions;
    cls.action_count = 12;
    cls.slot_count = sizeof kSlots / sizeof kSlots[0];
    cls.create = create;
    cls.destroy = destroy;
    character = api->players->register_class(self, &cls);
    if (character < 0) return 2;
    for (const auto& row : kTrickRows) api->players->add_move_row(self, character, row);
    // the Judgement Cuts have no rows: cut_begin (slot 147) starts them
    static const uint32_t kCutIds[] = {ds::kIdCut, ds::kIdCutJr, ds::kIdAirCut, ds::kIdAirCutJr};
    for (uint32_t id : kCutIds) api->players->add_move(self, character, id, &cut_tick);

    const char* saved = api->config_get(self, "play");   // "plugin.vergil.play" in dmc4_hook.cfg
    const char* env = std::getenv("DMC4_VERGIL_PLAYER1");
    play = (saved && saved[0] == '1') || (env && env[0] == '1');
    applied = !play;   // nothing to undo when off

    if (std::strcmp(api->imgui_version, IMGUI_VERSION) == 0) {
        void *alloc_fn, *free_fn, *user_data;
        api->imgui_allocators(&alloc_fn, &free_fn, &user_data);
        ImGui::SetAllocatorFunctions(reinterpret_cast<ImGuiMemAllocFunc>(alloc_fn), reinterpret_cast<ImGuiMemFreeFunc>(free_fn),
                                     user_data);
        api->on_panel(self, on_panel, nullptr);
    }
    api->on_frame(self, on_frame, nullptr);
    return 0;
}
