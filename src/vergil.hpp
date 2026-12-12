// vergil.hpp: what the plugin's modules share (Special Edition Vergil as a player class; Vibed/Vergil/README.md).
// Plugin API 15. Modules: plugin.cpp (registration, panel), slots.cpp (his vtable slots, rows), helpers.cpp,
// se_events.cpp (SE's LMT event windows), tricks.cpp, cut.cpp (Judgement Cut), effects.cpp (SE effect list 0x39),
// swords.cpp (summoned swords and formations), combob.cpp (Combo B's marks).
#pragma once
#include "dmc4_plugin.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

extern const dmc4_api* api;
extern dmc4_plugin* self;
extern int character;   // his character number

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
    uint16_t seq_speed_motion;   // the motion whose speed an SE speed window set (SE mIsMotionSeqSpeed), 0xFFFF none
    uint8_t jump_buf;            // Trick Down: jump pressed during the warp, handed to the landing's C_JUMP window
    uint8_t cut_old_action;      // the action before the cut (SE mActionNoOld at its phase 0): the shells' target rule
    // the summoned swords (SE uPlayerVergil::cSSwordCtrl): the next shot's spot, its buffered press, the cool-down
    uint8_t ss_index;            // SSword_Pos index of the next shot (6 = in front, the first after a pause; then 1-5, 0)
    uint8_t ss_reserve;          // a gun press waiting for the cool-down (mReserveType SST_NORMAL)
    uint8_t pad1[2];
    float ss_interval;           // frames until the next shot may go (mInterval[SST_NORMAL])
    float ss_idle;               // frames since the last shot (mShotIndexResetTimer: 60 = back to spot 6)
    // the formations (SE's gun-charge commands 85-88 / 100, measured against the target; cSSwordCtrl::mType)
    float gun_hold;              // frames the gun has been held
    float back_timer;            // Rain's command: frames left since the lever was back (15)
    float rain_timer;            // ... and since it was forward after that (15): a gun press now is Rain
    float circle_push;           // Circle's delete: frames the gun has been held again after a release (80 = shoot)
    uint8_t cmd;                 // this tick's command: 1 Circle, 2 Gale, 3 Assault, 4 Rain (one tick, as the game's)
    uint8_t circle_enable;       // mIsEnableCircle: the gun was released since the last formation
    uint8_t form_reserve;        // a formation to make at checkShot (mType 2-5 as 1-4)
    uint8_t circle_released;     // the gun went up while a circle was out (its delete counts from the next hold)
    uint16_t fx_motion;          // the motion the motion effects last looked at (effects.cpp)
    uint8_t ds_fx_phase;         // the cut charge's effects (SE mDSlashEffectPhase): 0 none, 1 the glow, 2 the cue shown
    uint8_t ds_fx_ins;           // the cue has been shown this charge (SE mDSlashEffectIns)
    float fx_frame;              // ... and its frame
    float ds_fx_wait;            // SE mTameEffectWaitTime: frames of charge before the glow (DSlash_EffectTameFrame)
    float down_carry[2];         // the aerial Trick Down: his horizontal speed (x, z) when it started, fading (ours)
    uint8_t trick_fwd_air;       // Trick Forward started in the air (ours)
    uint8_t down_air_jdc;        // melee went down during the aerial Trick Down's wind-up / drop: its cut is an air one
    uint8_t turn_grace;          // ours: ticks se_turn still re-aims the move (a late lock-on release / flick counts)
    uint8_t turn_atck;           // ... for this attack id (low byte)
    int32_t held_prev;           // the short weapon held last tick (weapons.cpp: what a change does)
    uint32_t yamato_parts[2];    // the Yamato's blade / sheath part masks while Beowulf hides them
    // the Force Edge moves (forceedge.cpp; SE mActFlag[0] / mActCnt[0])
    uint8_t fe_flag0;            // Stinger: the ledge jump is armed; High Time Jump: free2's gravity switch is done
    uint8_t fe_tier;             // Helm Breaker's height tier (0-2)
    uint16_t fe_motion;          // the motion the event windows were last read on (a new one restarts the window scan)
    uint8_t ds_fx_hand;          // the charge glow was spawned for the sheath in his left hand (joint 153), else the hip
    uint8_t rt_out;              // Round Trip: Force Edge is thrown (SE mIsRoundTrip, the player's and the weapon's)
    uint8_t rt_free2;            // the air Round Trip switched to his gravity at free2
    uint8_t tu_delay;            // ours: ticks a style press has waited for melee (Over Drive) before Trick Up; 0xFF = go
    // Round Trip (roundtrip.cpp; SE uPlayerVergil::updateRoundTrip, uPlWpVergilForceEdge's throw)
    float rt_timer;              // ticks before the sword comes back by itself (mRoundTripFrame)
    dmc4_shell rt_shell;         // the thrown sword
    float push_timer;            // SE mSamePushTimer: ticks left for style (melee held) to turn the move into Over Drive
    uint32_t push_atck;          // the attack the push window was opened for
    // Beowulf (beowulf.cpp; SE mBWSaveTimer / mChargeLv / mBW_GRK_RollNum / mIsHitMessage)
    float bw_timer;              // the charge's ticks
    uint8_t bw_level;            // the charge level reached (0-2, 3 = max)
    uint8_t bw_just;             // released in a just window
    uint8_t bw_roll;             // Lunar Phase rolls done (not reset at a ground start, as SE)
    uint8_t bw_hit;              // his attack hit something since the move cleared it (hit_message)
    uint8_t bw_hitfx;            // Lunar Phase's hit effect is out
    uint8_t bw_fall;             // Lunar Phase's finish fell to -15 / Divine Dragon's air pose played
    uint8_t bw_free;             // Lunar Phase's finish saw its free0
    uint8_t bw_dmg;              // the just release's x1.5 is on his collision manager
    int8_t disp_weapon;          // the weapon drawn: the held one, or during an attack the one it started with (weapons.cpp)
    uint8_t disp_atck;           // the attack id (low byte) disp_weapon was taken for; 0 = none
    uint8_t bw_pad[2];
    // Judgement Cut End (jce.cpp; SE moveAtck_Yamato_D_Slash_Zetsu's mActTimer[2] / mActFlag[0-3] / mZanzouFlag1-2)
    float jce_timer2;            // ticks before the enemies are held (Zetto_EnemyFixFrame)
    uint8_t jce_flags;           // 1 free0 seen, 2 shell made, 4 enemies held, 8 effect at free2, 0x10 / 0x20 afterimages
    uint8_t jce_hidden;          // he is hidden (his unit's UATTR_DRAW cleared) between the dash and the finish
    // Force Edge's charge effects on the sword (drive.cpp fe_charge_fx_update; SE mRoundEffectPhase / mDriveEffectPhase)
    uint8_t rt_fx_phase, drive_fx_phase;
    uint16_t fe_hold;            // ticks melee has been held with Force Edge in hand (SE getCmdTameTime of command 30)
    uint8_t bw_charging;         // a Beowulf charge loop is on (its gauntlet glow scrolls at the level's speed)
    uint8_t jce_pad[5];
    float bw_uv[4];              // the gauntlet glow materials' scroll (SE mBW_UVanimMaterial[0-3]'s frame / 400)
    // ours: the lock-on target's position trailing the real one (tricks.cpp trick_lag_update), where the air trick aims
    void* lag_target;            // the target lag_point follows (reset to its position when the target changes)
    float lag_point[3];
    // Devil Trigger (devil.cpp; SE mDevilType / mDevilTypeReq / mChgDevilTypeTimer / mReserveDevilTrigger / mDevilEffectFix)
    uint8_t dt_type;             // the form shown: 0 human, 1 NORMAL (pl032), 2 GENUINE (pl033, with Beowulf)
    uint8_t dt_req;              // the form asked for; isDevilTrigger (slot 134) = dt_req != 0
    uint8_t dt_reserve;          // a DT press waiting for an air trick / Trick Up / Judgement Cut End to end
    uint8_t dt_effect_fix;       // DT Lunar Phase keeps its DT effects if DT ends during it
    uint8_t dt_wings;            // NORMAL's wings out (Yamato air attacks; landing puts them away)
    uint8_t dt_pad[3];
    float dt_timer;              // the change's countdown: 32 in, 25 out; the models swap at 10
    uint8_t dt_pad2[4];
    // the Doppelganger (doppel.cpp; ours, DMC5 Vergil's: the user 2026-12-06): his inputs each tick, which the clone
    // plays back after its mode's delay (kept here, in the player object, so a rollback rewinds them)
    struct DgInput {
        uint32_t on;             // interface buttons (+0x140C)
        float yaw;               // the stick's world yaw (+0x1420)
        uint8_t level;           // the stick's level 0-2 (+0x141C)
        uint8_t dgtl;            // its digital directions (+0x1424)
        uint8_t pad[2];
    };
    void* dg_clone;              // the clone: made on his first tick in a room (as Nero's stand in his setup), kept
    uint8_t dg_mode;             // 0 put away (hidden, idle); else the d-pad direction of its delay: 1 up, 2 right, 3 left
    uint8_t dg_weapon_pending;   // give it his held weapon once its weapons exist
    uint8_t dg_made;             // tried to make it this room (one try: a failure doesn't retry every tick)
    uint8_t dg_pad;
    float dg_tap_timer;          // a second press of the same direction within this recalls it
    float dg_grace;              // ticks after a call / recall it takes no input (he repositions)
    uint16_t dg_head;            // the ring's next entry
    uint16_t dg_pad3;
    uint32_t dg_count;           // entries recorded
    uint32_t dg_start;           // the first entry it may play: none from before a grace ended, none it already played
    DgInput dg_hist[64];
    uint8_t rt_drive_hold;       // melee has been held since Over Drive / Drive: no Round Trip from this hold (slots.cpp)
    uint8_t rapid_melee;         // DT Rapid Slash: 0 / 1 melee held since it started (SE mActFlag[1]), 2 = not in it
    uint8_t dg_pad2[2];
};
static_assert(sizeof(VergilFields) % 16 == 0, "keep the size a multiple of 16");

// ---- his slots (DX9 Dante's vtable numbering; SE uPlayerVergil's numbers in Vibed/RE/vergil_se.md) ----
// The DX9 uPlayer fields they use (dmc4_hook sdk/uPlayer.hpp): the action phase mBdyAction[1].phase +0x1504, the
// action number +0x14F0, mMotionFrameEnd[0] +0x2A54, the velocity +0xEC0 / +0xED0, the lock-on stance mPose: motTbl
// +0x16DC, minRad / maxRad +0x16E8 / +0x16EC.
template <typename T> inline T& at(void* p, uintptr_t off) { return *reinterpret_cast<T*>(static_cast<char*>(p) + off); }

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

struct SeWindow { uint16_t motion; uint8_t bit; uint16_t work; uint16_t from, to; };

// rPlayerParamVergil::mAirTrick (SE chartbl\pl030param; Vibed/RE/pl030param_fields.json), as constants for now
namespace trick {
// ours (the user, 2026-12-06: "lag behind enemy's position a bit for more interesting positioning"): the air trick aims
// at a point that follows the lock-on target at this share a tick, about kLagKeep / (1 - kLagKeep) ticks behind a moving one
constexpr float kLagKeep = 0.85f;
constexpr float kWarpFrame = 5.0f, kNextWait = 1.0f, kGroundY = 200.0f, kOffsetY = -150.0f, kOffsetZAir = 85.0f,
                kLimitFrame = 20.0f;
constexpr float kUpRange = 270.0f, kUpFrame = 2.0f, kUpStickMove = 30.0f, kUpAfterSpeedY = 18.0f, kUpAfterGravity = -0.1f;
constexpr float kDownGRange = 180.0f, kDownGFrame = 3.0f, kDownGSpeedMag = 0.88f;
// kDownASpeedMag: SE 0.6 (the landing slide stops within ~30 cm); ours 0.85 (the user, 2026-12-05: "a slight backward
// motion so it has inertia and distance"): the drop's 20 cm a frame carries into the landing, ~1.1 m of slide.
// kDownACarryKeep (ours, same day, "still lacks inertia"): no dead stop in the air: his horizontal speed when the trick
// starts is kept, fading to this share a frame, under the backward drift (kDownARange / kDownAFrame) from the wind-up on
constexpr float kDownARange = 60.0f, kDownAFrame = 3.0f, kDownASpeedY = -120.0f, kDownASpeedMag = 0.85f,
                kDownACarryKeep = 0.9f;
constexpr float kSideRange = 100.0f, kSideFrame = 3.0f, kSideSpeedMag = 0.9f, kSideMoveRot = 75.0f;
constexpr float kSideAirFall = 10.0f;   // ours: the air Trick Side falls from this arrival frame (0x509 / 0x50A's windows open)
constexpr float kTurnStart = 0.34906587f, kTurnLockOn = 0.41887903f;   // cRotateCtrl::request / setLockOnTargetAngle
// his trick motions (bank 5, pl030_02); their free0 / speed frames are SE's events (kSeWindows)
constexpr int kAirStart = 0x500, kAirLand = 0x501, kAirAir = 0x502, kDownG = 0x504, kDownA = 0x505, kDownLand = 0x506,
              kUp = 0x50F, kSideL = 0x507, kSideR = 0x508, kSideEndL = 0x509, kSideEndR = 0x50A;
// his rows' ids (SE's; Trick Down and Trick Side have no row in SE: 87 / 88 are ours) and actions (SE's numbers, his own
// action table)
constexpr uint32_t kIdAirTrick = 82, kIdTrickUp = 86, kIdTrickDown = 87, kIdTrickSide = 88;
// the lock-on + forward Trick Up row's own id (it starts Trick Up, id 86): sharing 86 with the unlocked row broke the
// unlocked one's buffered press (the user, 2026-12-07: "no unlocked trick up")
constexpr uint32_t kIdTrickUpLock = 89;
constexpr int kActAirTrick = 36, kActTrickUp = 39, kActTrickSide = 40, kActDownGround = 41, kActDownAir = 42;
// Trick Forward (ours, the user 2026-12-05: "a back+forward trick that teleports him a short distance forward"): action
// 47 (past SE's 35-46), lock-on + back then forward + style; a warp of kFwdRange cm over kFwdFrame frames toward the
// lock-on target (only its direction: the distance is fixed and he passes through enemies, the user's pick), then a
// slide easing off at kFwdSpeedMag a frame
constexpr int kActTrickForward = 47;
constexpr float kFwdRange = 300.0f, kFwdFrame = 3.0f, kFwdSpeedMag = 0.6f;
}

// DX9 uPlayer fields the SE helpers below write (Vibed/Vergil/se_physics.md "field map")
namespace pf2 {
constexpr uintptr_t kActStat = 0x1554, kAtckIdOld = 0x1568, kRotIsMove = 0x1708, kRotMax = 0x1714, kJumpAtckCnt = 0x1E7D,
                    kWJumpCnt = 0x1E7E, kMotionWord = 0x28A8, kPlParam = 0x1E9C;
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
// the charge / cut effects (effects later; the sounds are effects.cpp's / cut.cpp's), the air cuts' rise per air attack (mJumpAtckCnt).
namespace ds {
constexpr float kTameSeqBegin = 25.0f, kJustReserve = 1.0f, kJustFrame = 4.0f, kTameLoop = 90.0f, kJustInterval = 60.0f,
                kEffectTame = 5.0f;   // DSlash_EffectTameFrame: charge frames before the charge glow
constexpr int kChainHold = 10;   // ours: ticks melee must be held at a cut's just frame for the chain (no mashing)
constexpr float kMaxDistance = 2000.0f, kOffsetY = 150.0f, kOffsetZ = 500.0f;
constexpr float kBeginCol = 10.0f, kLoopCol = 5.0f, kRadiusLv1 = 100.0f;
constexpr int kLoopColCount = 2;
constexpr float kAirSpeedY = 6.0f, kAirGravity = -0.2f, kAirJrSpeedY = 4.0f, kAirJrGravity = -0.1f;
constexpr float kAirComboAddSpeedY = -0.3f;          // mYamato.AirComboLoop_AddSpeedY
// ours (the user, 2026-12-05: "the gravity after jdc is too fast"): the air cut's end 0x119 switches to this at its
// free2 (frame 2) instead of SE's fall gravity (pl_param[94], -1.5: from 3.5 m he hit the floor 20 ticks later at
// 32 cm a tick, mid-motion); SE StingerAir's -0.5. The fall after the motion keeps the player's own gravity.
constexpr float kAirEndGravity = -0.5f;
constexpr int kCut1Count = 4, kJrCount = 0;          // DSlash1_Count / DSlashJR_Count: added to the air attack count
constexpr uintptr_t kJumpAtckCnt = 0x1E7D;           // mJumpAtckCnt (DX9 byte)
constexpr uint32_t kIdCut = 14, kIdCutJr = 17, kIdAirCut = 20, kIdAirCutJr = 23;
constexpr int kMotStart = 0x114, kMotCut = 0x115, kMotEnd = 0x116, kMotAirStart = 0x117, kMotAirCut = 0x118,
              kMotAirEnd = 0x119, kMotJr = 0x126, kMotAirJr = 0x127;
constexpr uintptr_t kMotion = 0x28A8, kBtnRel = 0x1414;
constexpr uint32_t kMelee = 0x1;
}

// 146 movePlayerBefore (SE uPlayerVergil 0x4E5C10): the Judgement Cut charge (cDSlashCtrl::update) and its shells, every
// tick before checkBeforeAction (a release starts the cut that tick) and through hit stop (moveAction skips slot 153 then)
// ---- the summoned swords (V4.3: the single sword; Vibed/Vergil/v4_summons.md) ----
// SE uPlayerVergil::cSSwordCtrl (update 0x4F7970 from movePlayerBefore, checkShot 0x4F76F0 from checkBeforeAction) and
// uPlVergilShell_SummonsSword (0x518D80: setPhase 0x518270, update 0x5189C0, hitMessage 0x517790) on dmc4_hook's shells.
// A gun press (his row 'M', attr 8, in the C_GUN window) reserves a shot; it goes when the cool-down is over, from the
// next spot of SSword_Pos. The sword waits SSword_ShotFrame frames aiming at the lock-on (soft) target, then flies
// straight; the hit that sticks is its only damage; stuck, it stays SSword_StabFrame frames (4 at most in one enemy).
// Values: rPlayerParamVergil::mSSword (chartbl\pl030param; Vibed/RE/pl030param_fields.json) at sword level 2 (SE's skill
// mSSwordLv; every skill is his). Sounds: swords.cpp. Not yet: effects (stand-ins wait for Albam's SE effects), the shot pose
// (setPoseHold), Concentration, the DT mirrored shot, automatic mode.
namespace ss {
constexpr int kLv = 2;
constexpr float kPos[7][3] = {{-60, 200, 50}, {-110, 150, 50}, {-80, 100, 50}, {80, 100, 50}, {110, 120, 50},
                              {60, 200, 50},  {0, 135, 150}};
constexpr float kInterval[3] = {25, 18, 13}, kShotFrame = 12, kSpeed = 130, kRange[3] = {1000, 1600, 3200},
                kStabFrame[3] = {180, 360, 720}, kIdleReset = 60, kPoseFrame = 25;
constexpr int kStabMax = 4, kFirstIndex = 6;
constexpr int kCol[3] = {6, 22, 23}, kAtk[3] = {9, 33, 34};   // Collision\pl030Shl groups / entries by level
constexpr uint32_t kIdSword = 77;                             // his row 'M' (SE atckId)
constexpr const char* kModel = "model\\game\\wp045\\wp045_01";
}

// ---- the formations (V4.5): SE createSSwordCircle / Gale / Assault / Rain and their shells ----
// uPlVergilShell_SSwordCircle (0x514E60), _SSwordGale (0x515760), _SSwordAssault (0x5137B0), _SSwordRain (0x516BD0), at
// sword level 2 (rPlayerParamVergil::mSSword*). Each costs 1000 of the Devil Trigger gauge (+0x1F24). Inputs (SE rows
// 58 / 61-64, attr 9, in the C_GUN window like the single sword; the commands' directions against the lock-on target):
// Circle = the gun held 40 frames, stick at rest, or 60 frames with the lock-on and any direction; Gale = lock-on + back
// + the gun held 20; Assault = lock-on + forward + the gun held 20; Rain = lock-on, back then forward (15 frames each)
// and a gun press. Sounds: swords.cpp. Not yet: effects, Gale's stuck sword, the circle kept across room changes, Concentration.
namespace fm {
enum Kind : uint8_t { kNone = 0, kCircle = 1, kGale = 2, kAssault = 3, kRain = 4 };
constexpr float kCost = 1000.0f;
constexpr uintptr_t kGauge = 0x1F24;
constexpr uint32_t kIdCircle = 78, kIdGale = 79, kIdAssault = 80, kIdRain = 81;   // SE's atckIds 'N' 'O' 'P' 'Q'
constexpr const char* kModel = "model\\game\\wp045\\wp045";
// Circle
constexpr float kCirPush = 40, kCirPushAny = 60, kCirRMin = 10, kCirRMax = 140, kCirHeight = 125, kCirSpeed = 5.3f,
                kCirSwingW = 1, kCirSwingH = 12, kCirFrame = 1980, kCirPushShot = 80, kCirRotStop = 5, kCirStopWait = 1,
                kCirShotSpeed = 100, kCirPullFrame = 3, kCirPullSpeed = 20, kCirPullRate = 0.99f, kCirRange = 2500,
                kCirDelay = 2;
constexpr int kCirNum = 8, kCirHits = 7, kCirCol = 28, kCirAtk = 42, kCirShotCol = 26, kCirShotAtk = 40;
constexpr int kCirOrder[8] = {0, 4, 2, 6, 3, 7, 1, 5};
// Gale
constexpr float kGalePush = 20, kGaleRotFrame = 75, kGaleRadius = 220, kGaleRotSpeed = 15, kGaleRotRate = 0.95f,
                kGalePullFrame = 10, kGalePullSpeed = 45, kGalePullRate = 0.85f, kGaleFly = 100, kGaleFlyLen = 750,
                kGaleColFrame = 6;
constexpr int kGaleNum = 8, kGaleCoreCol = 18, kGaleCoreAtk = 30, kGaleBlowCol = 21, kGaleBlowAtk = 37;
// Assault
constexpr float kAsPush = 20, kAsUp[3] = {-100, 200, -50}, kAsDown[3] = {-150, 50, 50}, kAsShotFrame = 30,
                kAsInterval = 5, kAsPullFrame = 5, kAsPullSpeed = 30, kAsPullRate = 0.99f, kAsSpeed = 150, kAsRange = 2500;
constexpr int kAsNum = 8, kAsCol = 32, kAsAtk = 48;
// Rain
constexpr float kRainDraw = 2, kRainSky = 120, kRainHeight = 500, kRainPullFrame = 10, kRainPullSpeed = 3,
                kRainFall = 100, kRainGround = 100, kRainRing = 60, kRainCmd = 15;
constexpr int kRainNum = 24, kRainCol = 30, kRainAtk = 45, kRainPinAtk = 46;
}

// ---- Combo B's marks (V4.6): SE uPlVergilShell_ComboB (create 0x50DC50, update 0x50DDC0, impact 0x50E450) ----
// Combo B (atck 7, MoveDef vergil_007_yamato_b_combo, motion 0x105) marks every enemy it hits (checkCreateShell_ComboB
// 0x4F64F0; at most 5 on one target): a mark sticks to the target's centre, shows after 2-5 frames and, 25 frames on,
// makes a 0-damage tag hit (Collision\pl030Shl group 16, entry 32). The impact motion (hand-off 0x88, motion 0x108) at
// its free0 (frame 17: the MoveDef file's trigger) makes every mark hit (group 3, entry 6: 90 damage, slow 1.5 for 10
// frames through sdk/HitSlow), then they go; leaving the combo first takes them away unimpacted. Not yet: effects
// (ec130_01v4-6), the shakes, the air-trick timer it gives the target, DT Rapid Slash's IAI marks (V6).
namespace cb {
constexpr uint32_t kIdCombo = 7, kIdImpact = 0x88;
constexpr int kMotCombo = 0x105, kMotImpact = 0x108;
constexpr float kImpactFrame = 17.0f, kTagFrame = 25.0f, kImpactLife = 10.0f;
constexpr int kMax = 5, kTagCol = 16, kTagAtk = 32, kImpactCol = 3, kImpactAtk = 6;
// the human-form Rapid Slash marks' impact (ours, the user 2026-12-13: "no embedded blade + launch in human mode, just
// attacks"): pl030Shl entry 17 (SE's unused "nouse"), made a normal hit by tools/patch_atk.py: 50 damage, interrupt
// level 3 (entry 49's), no blown level, damage type 0
constexpr int kHumanImpactAtk = 17;
// Rapid Slash (SE moveAtck_Yamato_SprintIAI 0x4DBE80; our MoveDef ids 28 / 0x82 / 0x83, DT 29 / 0x84 / 0x85)
constexpr uint32_t kIdRapid = 28, kIdRapidDash = 0x82, kIdRapidEnd = 0x83, kIdRapidDt = 29, kIdRapidDtDash = 0x84,
                   kIdRapidDtEnd = 0x85;
constexpr int kMotRapidEnd = 0x11E, kMotRapidDtEnd = 0x12A;
// ours: the human end motion marks its hits up to this frame, as the DT end does (0x12A free0 10, frames 6-22)
constexpr float kRapidEndMarkUntil = 22.0f;
constexpr float kAppearMin = 2.0f, kAppearMax = 5.0f;   // mYamato params +500 / +502; x5 for the Rapid Slash marks
}

// ---- the shells' own state (api->shells fields) ----
struct SwordFields {
    void* player;
    float frame;          // phase 1: frames left aiming; phase 3: frames left stuck
    float time, max_time; // phase 2: frames flown, the range's worth
    float dir[3];
    uint8_t phase;        // 1 aim, 2 fly, 3 stuck
    uint8_t index;
    uint8_t pad[2];
};

struct FormFields {
    void* player;
    void* target;
    float frame, timer, angle, radius, speed, dist, bob;
    float pos[3];      // Circle: unused; Assault: its spot in his frame; Rain: its place above the enemy
    float dir[3];
    uint8_t kind, phase, index, count;
    int8_t hits;
    uint8_t armed, pin;
    uint8_t shot_sound;   // Circle: the sword that also plays the release's whoosh on him when it shoots (SE mShotSound)
};

struct MarkFields {
    void* player;
    void* target;
    float age, appear, life;
    uint8_t tagged, impact, shown, iai;   // iai: a Rapid Slash (DT) mark (SE mIsIAI)
    int8_t delay;                         // its order on that enemy (SE mDelayIndex): the impacts' stagger
    uint8_t pending;                      // the impact is set off, waiting out its stagger
    uint8_t human;                        // ours: a human-form Rapid Slash mark: no blade, a plain hit
    uint8_t sound_step;                   // its sound routine (SE mSeRoutine): 0 not shown yet, 1-3 the timers, 4 done
    float impact_timer;                   // ... frames left (SE mImpactTimer)
    float sound_timer;                    // frames to the routine's next step (SE mSeTimer)
};

struct CutFields {
    float age;
    uint8_t hits, lv;
    uint8_t just;     // a just-release cut's shell (SE mJust: its sound)
    uint8_t index;    // its number in the cut (SE mIndex: the just sound plays on the first only)
    void* unit;       // the enemy it landed on (ours: followed until the first hit), null = a fixed spot
    float ofs[3];     // its place relative to that enemy's centre (SE's point choice and jitter kept)
};

// ---- shared data ----
extern const SeWindow kCutChain[14];   // se_events.cpp: the plugin's Judgement Cut chain windows
extern const uint32_t kActions[13 * 2];
extern const uint32_t kSwordRow[14];
extern const uint32_t kFormRows[4][14];
extern const uint32_t kTrickRows[5][14];
extern const dmc4_player_slot kSlots[];
extern const int kSlotCount;
extern int g_cut_cls;
extern int g_jdc_effect;
extern int g_sword_cls;
extern int g_form_cls;
extern int g_mark_cls;

// ---- helpers.cpp ----
void clear_speed(void* pl);
VergilFields* fields_of(void* pl);
float delta(void* pl);
void face(void* pl, float yaw);
float frame(void* pl);
bool motion_end(void* pl);
uint32_t motion_word(void* pl);
float rad_clamp(float a);
float back_yaw(void* pl);
void open_cancels(void* pl);
void set_jump_stat(void* pl, bool set_ang);
void set_land_stat(void* pl, bool fall_check);
void snap(void* pl);
void rotate_request(void* pl, float yaw, float max);
bool lockon_yaw(void* pl, float* yaw);
float fall_gravity(void* pl);
void se_speed(void* pl, VergilFields* f);
void set_atck_id(void* pl, uint32_t id);
void init_jump_begin(void* pl, int type);
void body_weight(void* pl, int32_t w);
int se_free0(void* pl, VergilFields* f);
bool alive_enemy(void* u);
// his sounds (dmc4_hook API 22 players->sound; the banks of his character file's sound set): SE's cSECtrl::request /
// stop (Vibed/RE/sound_use_vergil.md section 2). Banks: 0 core, 1 style. joint -1 = on the owner (NULL = him)
enum SoundBank : int { kBankCore = 0, kBankStyle = 1 };
void play_sound(void* player, int bank, int id, void* owner = nullptr, int joint = -1, const float* pos3 = nullptr);
void stop_sound(void* player, int bank, int id);
// looping sounds (the charge loops) and their stops: skipped for a Doppelganger (helpers.cpp)
void play_loop_sound(void* player, int bank, int id, void* owner = nullptr, int joint = -1);
void stop_loop_sound(void* player, int bank, int id);
bool within(void* pl, const float* q, bool limit = true);
uintptr_t lock_target(void* pl, int a, int b);
void* lock_unit(uintptr_t t);
float lock_length(uintptr_t t);
uint32_t rnd_next(uint32_t& s);
float rnd_unit(uint32_t& s);

// ---- se_events.cpp ----
const SeWindow* se_window(uint32_t motion, uint8_t bit, float frame, float from_frame = -1.0f);
int se_work(uint32_t motion, uint8_t bit);
float se_begin(uint32_t motion, uint8_t bit);

// ---- tricks.cpp ----
void trick_point(void* pl, VergilFields* f, bool first, float out[3]);
void trick_lag_update(void* pl, VergilFields* f);
// devil.cpp
bool __fastcall dt_enabled(void*, void*);
bool __fastcall is_devil_trigger(void* pl, void*);
float __fastcall dt_down_val(void* pl, void*);
float __fastcall dt_hp_recover(void*, void*);
float __fastcall dt_keep_frames(void*, void*);
bool __fastcall check_devil_trigger(void* pl, void*);
void dt_update(void* pl, VergilFields* f);
uint32_t dt_body_parts(void* pl, const VergilFields* f);
void dt_action(void* pl, int action);
uint32_t fx_group(void* pl, uint32_t g);
// doppel.cpp
void doppel_input(void* pl, void*);
void doppel_update(void* pl, VergilFields* f);
bool is_clone(void* pl);
bool clone_hidden(void* pl);
void air_trick(void* pl);
void trick_up(void* pl);
void trick_down(void* pl, bool ground);
void trick_side(void* pl);
void trick_forward(void* pl);
int stick_side(void* pl);

// ---- cut.cpp ----
void ds_reset(VergilFields* f);
void ds_post_set_action_atck(VergilFields* f);
bool chain_possible(void* pl);
bool is_trick_action(uint32_t a);
bool is_cut_id(uint32_t id);
void ds_update(void* pl, VergilFields* f);
void* first_last_hit(VergilFields* f, void* pl, float out[3], bool limit);
void* cut_target(void* pl, VergilFields* f, uint32_t id);
void* cut_place(void* pl, VergilFields* f, float out[3]);   // where a cut shell lands; the enemy it's on, if any
void cut_shell_update(dmc4_shell s, void* fp, float dt);
void cut_spawn(void* pl, VergilFields* f, bool just);
void cut_hits_update(void*, VergilFields*);
void cut_air_fall(void* pl, VergilFields* f, float fr, float prev);
void cut_tick(void* pl, uint32_t id);
bool cut_begin(void* pl, VergilFields* f);

// ---- effects.cpp ----
void motion_effects_update(void* pl, VergilFields* f);
void ds_charge_fx_update(void* pl, VergilFields* f);   // the cut charge's glow and its perfect-timing cue, each tick   // his SE motion effects (slash trails), each tick
void shell_fx(dmc4_shell s, int id, bool follow, uint32_t group = 0);   // group 0 = the base variant
void player_fx(void* pl, int id);

// ---- swords.cpp ----
void ss_spot(void* pl, int i, float out[3]);
void sword_aim(dmc4_shell s, SwordFields* w);
void sword_update(dmc4_shell s, void* fp, float dt);
void sword_hit(dmc4_shell s, void* fp, const dmc4_shell_hit* h);
void sword_wall(dmc4_shell s, void* fp, const float*, const float*);
bool gun_held(void* pl);
bool lock_held(void* pl);
float gauge(void* pl);
void spend(void* pl);
int forms(void* pl, uint8_t kind, dmc4_shell* out, int max);
bool target_center(void* u, float c[3]);
int lever(void* pl);
bool form_allowed(void* pl, VergilFields* f, uint8_t kind);
void form_inputs(void* pl, VergilFields* f);
// our Trick Forward's input (swords.cpp): back, then forward, then style while still forward and soon after
bool trick_forward_ready(void* player, const VergilFields* fields);
void trick_forward_used(VergilFields* fields);
dmc4_shell form_spawn(void* pl, uint8_t kind, int index, int count, const float pos[3]);
void form_create(void* pl, uint8_t kind);
void circle_place(dmc4_shell s, FormFields* w);
void circle_update(dmc4_shell s, FormFields* w, float dt);
void gale_update(dmc4_shell s, FormFields* w, float dt);
void assault_aim(dmc4_shell s, FormFields* w);
void assault_update(dmc4_shell s, FormFields* w, float dt);
void rain_update(dmc4_shell s, FormFields* w, float dt);
void form_update(dmc4_shell s, void* fp, float dt);
void form_hit(dmc4_shell s, void* fp, const dmc4_shell_hit* h);
void form_wall(dmc4_shell s, void* fp, const float*, const float*);
void ss_update(void* pl, VergilFields* f);
void ss_check_shot(void* pl, VergilFields* f);

// ---- combob.cpp ----
void mark_update(dmc4_shell s, void* fp, float dt);
void combob_on_hit(void* pl, void* enemy);

// ---- slots.cpp ----
int __fastcall battle_footwork(void*, void*);
void __fastcall long_weapon_change(void* pl, void*);
bool __fastcall wall_jump_begin(void* pl, void*);
bool __fastcall jump_begin(void* pl, void*);
bool __fastcall before_action(void* pl, void*);
void __fastcall taunt(void* pl, void*);
void flip_step(void* pl, int motion, float footwork_interp);
void __fastcall flipped(void* pl, void*);
void __fastcall flipped_air(void* pl, void*);
int hit_slot_allowed(void* pl, int slot);           // the hook's hit slot filter (SE isEnableColBit, slots.cpp)
void rapid_melee_update(void* pl, VergilFields* f);  // ... its DT Rapid Slash melee latch, every tick
void __fastcall flip(void* pl, void*);
// ---- weapons.cpp (V5.1) ----
namespace wp {   // SE uPlWeapon::ID
constexpr int kYamato = 10, kBeowulf = 11, kForceEdge = 12, kGenEi = 13;
constexpr const char* kForceEdgeModel = "model\\game\\wp043\\wp043";
// a Doppelganger's (SE uPlWpVergilForceEdgeVision: the rim-glow afterimage copy)
constexpr const char* kForceEdgeVisionModel = "model\\game\\wp043\\wp043_v";
}
void register_weapons();
// Force Edge's coded moves (forceedge.cpp): ids as SE's (Lv2 where SE has two: all skills unlocked)
namespace fe {
constexpr uint32_t kIdHelm = 60, kIdHighTime = 61, kIdHighTimeJump = 62, kIdStinger = 68, kIdStingerAir = 70,
                   kIdStingerDt = 72, kIdStingerAirDt = 74, kIdMillionStab = 0x86,
                   kIdMillionStabEnd = 0x87;   // the A combo's Million Stab / its finish (MoveDef hand-offs)
}
void register_force_edge();   // its rows and ticks (plugin init)
// shared by the Force Edge ticks (forceedge.cpp): the lock-on turn, the SE event windows crossed since last tick
void se_turn(void* pl, float max);
void turn_grace_update(void* pl, VergilFields* f);
void begin_tick(void* pl, VergilFields* f);
int se_free(void* pl, VergilFields* f, uint8_t bit);
void end_tick(void* pl, VergilFields* f);
// Round Trip (roundtrip.cpp)
void register_round_trip();
void register_drive();
void register_beowulf();   // Beowulf's rows and ticks (beowulf.cpp)
void rising_dragon_tick(void* pl, uint32_t id);
void divine_dragon_tick(void* pl, uint32_t id);
void kick13_tick(void* pl, uint32_t id);
void bw_jump_redirect(void* pl);   // beowulf.cpp: the Beowulf jump (actions 44 / 45)
void bw_jump_begin(void* pl);
void bw_jump_air(void* pl);
void bw_damage_update(void* pl, VergilFields* f);
void bw_uv_update(void* pl, VergilFields* f);   // beowulf.cpp: the gauntlets' glow scroll, every tick   // beowulf.cpp: the just release's x1.5, every tick
void player_fx_joint(void* pl, int index, int joint, int id);   // effects.cpp: list 0x39 #index on a joint (id >= 0: registered)
void player_fx_end(void* pl, int id);
// effects.cpp: following him, registered under id (-1: not); ground = only the records of the ground's material
// (SE's setEffectConst with getEfctMtrlFlg: the stone dust / water splash / ... variants of a landing)
void player_fx_reg(void* pl, int index, int id, bool ground = false, uint32_t group = 0);
void player_fx_kill(void* pl, int id);
void player_fx_stay(void* pl, int index, const float* pos3, const float* quat4, int id, uint32_t group = 0);   // placed
void unit_fx(void* unit, int index, uint32_t group = 0);
void model_fx(void* pl, void* model, int index, int id, uint32_t group = 0);   // following a model of his   // following another unit (an enemy)
// Judgement Cut End (jce.cpp): its row, tick and shells; jce_start = SE's same-time push into it (drive.cpp)
constexpr uint32_t kIdJce = 31;
constexpr int kJceFxId = 13;   // its effects on him: erased on an action change (slots.cpp set_action_upper)
// JCE's ground halo (SE id 11). Ours 17: 7-11 are the Judgement Cut charge's (effects.cpp kills 7-11 when the charge
// display ends, and holding melee for JCE starts a charge: the halo died 25-40 frames in instead of looping to free0)
constexpr int kJceHaloId = 17;
void register_jce();
// hud.cpp: his SE HUD on Dante's cockpit (dmc4_hook API 20 api->hud; Vibed/Vergil/hud.md)
void register_hud();
void jce_tick(void* pl, uint32_t id);
void jce_show(void* pl, VergilFields* f);
namespace bw {
constexpr uint32_t kIdLeftStraight = 0x20, kIdRightBody = 0x21, kIdHyakuretsu = 0x24, kIdWhirlwind = 0x25,
                   kIdStarfall = 0x27, kIdStraight = 0x28, kIdKick13 = 0x29, kIdLunar = 0x2C, kIdLunarAir = 0x2D,
                   kIdLunarAirDt = 0x2E, kIdLunarDt = 0x2F, kIdRisingSun = 0x31, kIdRisingDragon = 0x32,
                   kIdDivine = 0x33, kIdDivineMax = 0x34;
}   // Drive and Over Drive (drive.cpp)
void same_time_push(void* pl, VergilFields* f);   // every tick: SE's style-while-melee-held push into Over Drive
void round_trip_hold(bool vergil);                  // command 30's hold: 60 while a Vergil lives, else the game's 150
void round_trip_update(void* pl, VergilFields* f);  // every tick: the thrown sword's clock and the recall
bool trick_window_cancel(void* pl, VergilFields* f, int weapon);
int held_weapon(void* pl);                          // the held short weapon's id (10 with a hook before API 16)
void place_weapons(void* pl, VergilFields* f);      // each tick (slot 146): the Yamato, Force Edge, a change's effects
void weapon_change(void* pl);                       // slot 147: the change buttons (SE's rules)
void weapon_change_gate_off(void* pl);
void* force_edge_model(void* pl);   // weapons.cpp: Force Edge's attached model, NULL if none
void fe_charge_fx_update(void* pl, VergilFields* f);   // drive.cpp, each tick              // slot 146: the same on ticks the game skips slot 147
int battle_footwork_motion(void* pl);
uint32_t weapon_motion(void* pl, uint32_t motion, void*);   // the class motion callback: idle / walk / runs / stance
uint32_t body_parts_for(void* pl);
void __fastcall move_player_before(void* pl, void*);
void __fastcall init_jump_begin_slot(void* pl, void*, int type);
bool __fastcall move_action_lower(void* pl, void*);
bool __fastcall check_atck_sub(void* pl, void*, uint32_t* row, uint32_t yoyaku);
bool __fastcall check_atck_etc(void* pl, void*, int id);
void __fastcall hit_message(void* pl, void*, void* group, void* other);
void __fastcall set_action_upper(void* pl, void*, int action);

// ---- plugin.cpp ----
void create(void* player, void* fields, void* user);
void destroy(void* player, void* fields, void* user);
void body_parts();
void on_frame(void*);
void on_panel(void*);
