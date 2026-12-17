// vergil.hpp: what the plugin's modules share (Special Edition Vergil as a player class; Vibed/Vergil/README.md).
// Plugin API 24 (the hook it ships with). Modules: plugin.cpp (registration, panel),
// slots.cpp (his vtable slots, rows), helpers.cpp (shared helpers, the move ticks' windows), se_events.cpp (SE's LMT
// event windows), tricks.cpp, cut.cpp (Judgement Cut), jce.cpp (Judgement Cut End), effects.cpp (SE effect list 0x39),
// swords.cpp (the single summoned sword, the gun commands), formations.cpp (Circle / Gale / Assault / Rain), combob.cpp
// (Combo B's and Rapid Slash's marks), weapons.cpp (his weapon objects, changes, body parts), beowulf.cpp, forceedge.cpp,
// roundtrip.cpp, drive.cpp (Drive / Over Drive, the same-time pushes), devil.cpp (Devil Trigger), doppel.cpp
// (Doppelganger), hud.cpp (his HUD).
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

// His own members, after the player object (dmc4_hook API class_fields; kept in the player object, so a netplay rollback
// rewinds them with him). Every Vergil (players 1 / 2, the Doppelganger) has his own.
struct VergilFields {
    uint32_t tag;        // 'VRGL' once created
    uint32_t serial;     // which Vergil this is (1, 2, ...): log lines only (not game state: a process-wide count)
    uint32_t taunts;     // taunts so far: picks between a rank's two (SE rolls MtRandom; this rolls back with him)
    // the tricks (SE uPlayerVergil::cAirTrickCtrl and his trick members)
    void* trick_target;      // the air trick's target unit
    float trick_point[4];    // its lock-on point (game cm), kept when the lock-on goes
    float trick_offset[4];   // the arrival offset beside the target, fixed at the warp's start
    float timer0, timer1;    // the state functions' mActTimer[0] / [1]
    float trick_wait;        // frames before the next air trick (cAirTrickCtrl::mWaitFrame)
    uint8_t trick_pad0;
    uint8_t trick_up_count;  // Trick Ups since he last stood (mTrickUpCount: one per air time)
    uint8_t trick_right;     // Trick Side goes to his right (SE mJump.type JUMP_TYPE_R)
    uint8_t trick_side_air;  // Trick Side started in the air
    float trick_yaw;         // the direction a trick moves him (mJump.moveAng)
    // Judgement Cut: SE uPlayerVergil::cDSlashCtrl (charge / release) ...
    uint8_t ds_update, ds_set_action, ds_just_release, ds_just_reserve, ds_enable_seq, ds_just_right;
    uint8_t clear_on_action;   // SE mSetActionClearSpeed: the next action starts at zero speed (Trick Side / Down)
    uint8_t ds_free2;          // the air cut switched to the fall gravity at free2
    void* ds_target;          // the cut's target (mDSlashCtrl.mpTarget)
    float move_prev_frame;    // the coded moves: the motion frame last tick (begin_tick / end_tick / window_crossed)
    float ds_interval;        // mTameJustInterval: frames before the next charge-loop just window
    void* last_hit[4];        // the enemies he hit last, newest first (SE cLastAttackCtrl, 10 there)
    float ds_just_time, ds_tame_time, ds_tame_window;
    float ds_reserve_srt, ds_reserve_end;   // the just-release buffer: frames before the motion's just frame
    uint32_t ds_motion, ds_atck_id, ds_action;   // last tick's motion word / attack id / action (motion / attack starts)
    // ... the cut actions (mActTimer[0] / mActCnt[0]); their hits are shells (cut.cpp, CutFields)
    float cut_timer;
    uint32_t cut_count;
    uint8_t ds_held;          // melee was held last tick (a release seen after a hit stop, which skips slot 153)
    uint8_t ds_cut_wait;      // ticks a released cut still waits for the move to let actions start (ours, cut.cpp)
    uint8_t ds_foreign_hold;  // melee held since before the Yamato was in hand: its charge counts as full (ours, cut.cpp)
    uint8_t pad0[1];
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
    uint16_t move_motion;        // the motion move_prev_frame belongs to (begin_tick: a new one restarts the window scan)
    uint8_t ds_fx_hand;          // the charge glow was spawned for the sheath in his left hand (joint 153), else the hip
    uint8_t rt_out;              // Round Trip: Force Edge is thrown (SE mIsRoundTrip, the player's and the weapon's)
    uint8_t rt_free2;            // the air Round Trip switched to his gravity at free2
    uint8_t drive_level;         // Drive's charge level (0-2) / Over Drive's waves sent (bits 1, 2): drive.cpp
    // Round Trip (roundtrip.cpp; SE uPlayerVergil::updateRoundTrip, uPlWpVergilForceEdge's throw)
    float rt_timer;              // ticks before the sword comes back by itself (mRoundTripFrame)
    dmc4_shell rt_shell;         // the thrown sword
    float push_timer;            // SE mSamePushTimer: ticks left for style (melee held) to turn the move into Over Drive
    uint32_t push_atck;          // the attack the push window was opened for
    // Beowulf (beowulf.cpp; SE mBWSaveTimer / mChargeLv / mBW_GRK_RollNum / mIsHitMessage)
    float bw_timer;              // the charge's ticks
    uint8_t bw_level;            // the charge level reached (0-2, 3 = max)
    uint8_t bw_just;             // released in a just window
    uint8_t bw_roll;             // the air Lunar Phase's rolls done
    uint8_t bw_hit;              // his attack hit something since the move cleared it (hit_message)
    uint8_t bw_hitfx;            // Lunar Phase's hit effect is out
    uint8_t bw_fall;             // Lunar Phase's finish fell to -15
    uint8_t bw_free;             // Lunar Phase's finish saw its free0 / Divine Dragon's hop air pose played
    uint8_t bw_dmg;              // the just release's x1.5 is on his collision manager
    int8_t disp_weapon;          // the weapon drawn: the held one, or during an attack the one it started with (weapons.cpp)
    uint8_t disp_atck;           // the attack id (low byte) disp_weapon was taken for; 0 = none
    uint8_t bw_pad[2];
    // Judgement Cut End (jce.cpp; SE moveAtck_Yamato_D_Slash_Zetsu's mActTimer[2] / mActFlag[0-3] / mZanzouFlag1-2)
    float jce_timer2;            // ticks before the enemies are held (Zetto_EnemyFixFrame)
    uint8_t jce_flags;           // 1 free0 seen, 2 shell made, 4 enemies held, 8 effect at free2, 0x10 / 0x20 afterimages
    uint8_t hidden_by;           // why his unit isn't drawn (HideReason bits; set_hidden): JCE's dash, a clone put away
    // Force Edge's charge effects on the sword (drive.cpp fe_charge_fx_update; SE mRoundEffectPhase / mDriveEffectPhase)
    uint8_t rt_fx_phase, drive_fx_phase;
    uint16_t fe_hold;            // ticks melee has been held with Force Edge in hand (SE getCmdTameTime of command 30)
    uint8_t bw_charging;         // a Beowulf charge loop is on (its gauntlet glow scrolls at the level's speed)
    uint8_t jce_pad[5];
    float bw_uv[4];              // the gauntlet glow materials' scroll (SE mBW_UVanimMaterial[0-3]'s frame / 400)
    uint8_t lag_spare[16];       // free (the trailing trick aim's target and point, reverted 2026-12-15)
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
        uint16_t tick;           // api->frame_count()'s low 16 bits when recorded (doppel.cpp: the clone skips this tick's)
    };
    void* dg_clone;              // the clone: made on his first tick in a room (as Nero's stand in his setup), kept
    uint8_t dg_mode;             // 0 put away (hidden, idle); else the d-pad direction of its delay: 1 up, 2 right, 3 left
    uint8_t dg_weapon_pending;   // give it his held weapon once its weapons exist
    uint8_t dg_made;             // tried to make it this room (one try: a failure doesn't retry every tick)
    uint8_t dg_pad;
    float dg_tap_timer;          // a second press of the same direction within this recalls it
    float dg_grace;              // ticks after a call / recall it takes no input (he repositions)
    uint16_t dg_pad3[2];
    uint32_t dg_count;           // entries recorded
    uint32_t dg_start;           // the first entry it may play: none from before a grace ended, none it already played
    DgInput dg_hist[64];
    uint8_t rt_drive_hold;       // melee has been held since Over Drive / Drive: no Round Trip from this hold (slots.cpp)
    uint8_t rapid_melee;         // DT Rapid Slash: 0 / 1 melee held since it started (SE mActFlag[1]), 2 = not in it
    uint8_t dg_pad2[2];
    float od_first_dir[3];       // Over Drive: the first wave's direction, which the second takes (drive.cpp)
    float dmc5_prev_frame;       // Void Slash's frame last tick, -1 outside it (dmc5.cpp: the rift at frame 42)
    uint16_t dodge_count;        // perfect dodges (dodge.cpp): the Concentration stand-in, read by nothing yet
    uint8_t od_pad[2];
    uint32_t ticks;              // his ticks since he was made (slots.cpp): seed_for's clock, rewound with him
    void* reflect_target;        // Starfall's bounce: the enemy its landing kick hit, followed (beowulf.cpp)
    uint16_t reflect_ticks;      // ... its ticks so far (0xFFFF: the held pose let go)
    uint8_t reflect_held;        // ... its kick pose is held
    uint8_t bw_dive_afterimage;  // Starfall off a wall run (wall_dive): its dive's ticks + 1 for the afterimages, 0 = none
    uint8_t tick_pad[4];
    float reflect_from[3];       // ... the enemy's position its first tick (its velocity from the second)
    float reflect_step[3];       // ... his straight line: cm a tick
    uint32_t reflect_shell;      // ... its hit (a shell following him), 0 = none
    uint8_t reflect_flight;      // ... ticks of his line
    uint8_t reflect_wall;        // ... started off a wall run (wall_bounce): no floor, and without a target its line
    uint8_t bw_wall_dive;        // Starfall started off a wall run (wall_dive): 1 along his facing, 2 at the lock-on's target
    uint8_t reflect_pad[1];      // (reflect_wall: without a target the bounce's line is the one wall_bounce stored)
    // his wall run (wallrun.cpp)
    float wr_normal[3];          // the wall's normal (game axes, toward him)
    float wr_point[3];           // a point on it
    float wr_dir[3];             // his run along it (up it on a climb)
    float wr_yaw;                // his facing on it
    float wr_lost;               // frames since the casts last found it
    float wr_sink;               // a sideways run's downward speed (cm a frame)
    int8_t wr_block;             // the block of pl030_wallrun playing, -1 none
    uint8_t wr_vertical;         // a climb
    uint8_t wr_on_left;          // the wall on his model's +x side
    uint8_t wr_pad;
    float wr_swoop_time;         // the Flying Swallow (wallrun.cpp): ticks flown, its length in ticks, its dip's
    float wr_swoop_length;       // starting speed down (cm a tick), its climb (cm a tick, the target's height over
    float wr_swoop_dip;          // the length)
    float wr_swoop_climb;
    uint8_t wr_swoop_melee;      // melee pressed again in the Flying Swallow (its Rising Star follow-up on a hit)
    uint8_t wr_swoop_slash;      // its end's slash (Aerial Rave's first hit) has started
    uint8_t wr_fs_fall;          // the fall after its slash: the Judgement Cut window stays open (wall_run_jdc_key)
    uint8_t wr_pad2;
    float wr_swoop_glide;        // the slash phase's horizontal speed (cm a tick), easing off
    float wr_swoop_top;          // the dive's top speed (cm a tick): by the distance with lock-on
    float wr_swoop_level;        // ticks to beside the target: wr_swoop_climb applies until then
    float wr_pad3[3];
    float grim_prev[3];          // the Grim Trick (tricks.cpp): his position last tick (SE mPosOld, for "passed the grip")
    float grim_pad;
    float grim_vel[3];           // ... its flight's velocity (cm a tick), set every tick
    float grim_pad2;
};
static_assert(sizeof(VergilFields) % 16 == 0, "keep the size a multiple of 16");

// ---- DX9 uPlayer fields (Dante's layout; dmc4_hook sdk/uPlayer.hpp, Vibed/Vergil/se_physics.md "field map") ----
template <typename T> inline T& at(void* p, uintptr_t off) { return *reinterpret_cast<T*>(static_cast<char*>(p) + off); }
namespace pf {
constexpr uintptr_t
    kDelta = 0x10,          // mDeltaTime
    kPos = 0x30,            // mPos (any unit's)
    kPartsDisp = 0x13C,     // uModel::mPartsDisp[0]: the body's part mask
    kFrame = 0x348,         // the motion frame
    kVelX = 0xEC0, kVelY = 0xEC4, kVelZ = 0xEC8, kAccX = 0xED0, kAccY = 0xED4, kAccZ = 0xED8,
    kBtnOn = 0x140C, kBtnTrg = 0x1410, kBtnRel = 0x1414, kBtnOnOld = 0x1418,   // the interface's buttons (Button below)
    kStickLevel = 0x141C,   // the left stick's level 0-2
    kStickYaw = 0x1420,     // ... its world yaw
    kStickDir = 0x1424,     // ... its direction code (0 at rest; 1 / 2 / 4 / 8 = up / down / left / right on the pad)
    kStickTrg = 0x1428, kStickRel = 0x142C,   // ... directions pressed / let go this tick
    kAction = 0x14F0, kActionOld = 0x14F4,    // mActionNo / mActionNoOld (Action below)
    kPhase = 0x1504,        // mBdyAction[1].phase: the action's phase
    kActLimit = 0x1550,     // bit 0: snap to the ground
    kActStat = 0x1554,      // 1 stand, 2 jump
    kAtckId = 0x1564, kAtckIdOld = 0x1568,
    kJumpData = 0x16B4,     // mJump: the jump table (36-byte entries [mode][5 types], control at +32)
    kJumpType = 0x16B8, kJumpMode = 0x16BC,
    kJumpAng = 0x16C0,      // mJump.moveAng
    kPoseAng = 0x16CC,
    kPoseStat = 0x16D0, kPoseHold = 0x16D4,   // mPose.stat (1 = POSE_ST_GUN) and its hold timer
    kPoseMinRad = 0x16E8, kPoseMaxRad = 0x16EC,
    kRotIsMove = 0x1708, kRotTarget = 0x170C, kRotNow = 0x1710, kRotMax = 0x1714,   // cRotateCtrl
    kYoyaku = 0x1760,       // mYoyakuAtckId
    kShortId = 0x1DB4,      // the held short weapon (SE uPlWeapon::ID)
    kEnableShortId = 0x1DC0,   // the short weapon a change is going to (== kShortId: no change pending)
    kMoveVel = 0x1E1C, kMoveAcc = 0x1E20,   // mMoveVel / mMoveAcc: the speed along kMoveAngle
    kMoveAngle = 0x1E24,
    kCollMgr = 0x1E8C,      // mCollMgr: his body's uCollisionMgr
    kChangeCoolShort = 0x1E70, kChangeCoolGun = 0x1E74,   // the weapon changes' cooldowns
    kChangeReqShort = 0x1E78, kChangeReqGun = 0x1E79,     // ... and their requests
    kJumpAtckCnt = 0x1E7D, kWJumpCnt = 0x1E7E,
    kPlParam = 0x1E9C,      // the player parameter block (rPlayerParam)
    kCancelGate = 0x1F50,   // mIsCancelCehckEnable
    kDtGauge = 0x1F24,      // mDevilTrg: the Devil Trigger gauge (10000 full)
    kDtTimer = 0x1E6C,      // mDevilTrgTimer
    kDtTrg = 0x2004,        // mIsDevilTriggerTrg
    kCoatModel = 0x20C4,    // mpCoatMdl
    kFlipCancel = 0x20C8,   // mIsFlipCancel (DX9 checkFlipCancel 0x804BC0)
    kDownMaxSpeed = 0x2164,
    kMotionWord = 0x28A8,   // the motion playing (low 16 bits)
    kMotionKeepClsn = 0x2A38,   // mMotionSetClsnNoClear: a re-set motion keeps the collision
    kFrameEnd = 0x2A54,     // mMotionFrameEnd[0]: the motion reached its end
    kMotCncl = 0x30C0,      // mMotCncl[8] (0x2C each; +4 mStat: 2 = open, +8 its press)
    kMotCnclJump = kMotCncl + 4 * 0x2C;   // C_JUMP
// the player parameter block (kPlParam), by float index
constexpr int kParamFallGravity = 94,   // -1.5: what setActionFall's kFallGravityParam stands for
              kParamWeaponCool = 55,    // the weapon change cooldown (+0xDC)
              kParamDownMaxSpeed = 103; // -45
}
// the interface's buttons (pf::kBtnOn / kBtnTrg / kBtnRel)
enum Button : uint32_t {
    kBtnMelee = 0x1, kBtnGun = 0x2, kBtnJump = 0x4, kBtnTaunt = 0x8, kBtnLockOn = 0x10, kBtnDevilTrigger = 0x40, kBtnSwordChange = 0x80,
    kBtnGunChange = 0x100, kBtnStyle = 0x200,
};
// his action numbers (pf::kAction): uPlayer's, then SE's own (his action table, slots.cpp kActions)
enum Action : int {
    kActFootwork = 1, kActJump = 6, kActJumpAir = 7, kActFall = 11, kActAttack = 12, kActSideJump = 18, kActTaunt = 23,
    kActEnemyStep = 25,
    kActDtOn = 32, kActDtOnAir = 33, kActDtOff = 34,   // devil.cpp
    kActBwJump = 44, kActBwJumpAir = 45,               // beowulf.cpp
};
// SE's LMT event group 2 bits (se_events.inc): free0-2 (the moves' own marks), the motion speed windows
enum SeBit : uint8_t { kSeFree0 = 0x12, kSeFree1 = 0x13, kSeFree2 = 0x14, kSeSpeed = 0x15, kSeSpeedWins = 0x16 };
// setActionFall's gravity argument that means "the player's own" (pl_param[94]), and its jump types
constexpr float kFallGravityParam = 1000000.0f;
constexpr int kJumpNormal = 6, kJumpAtckAfter = 8;   // JUMP_TYPE_NORM / ATCK_AFTER
// his registered effect ids (api->game->register_effect / player_fx_reg: SE's setEffectConst ids, ours where they clash)
enum FxId : int {
    kFxCutGlow = 7,        // the Judgement Cut charge's glow (effects.cpp; 7-11 end with the charge)
    kFxCutCharged = 8,     // ... the charged glow on the sheath
    kFxCutFlash = 11,      // ... the perfect-timing flash (ours)
    kFxBeowulfGlow = 12,   // Beowulf's charge / dive / Kick 13 glow (SE 12)
    kFxJce = 13,           // Judgement Cut End's effects on him: erased on an action change (slots.cpp set_action_upper)
    kFxRoundTrip = 14,     // Force Edge's Round Trip charge glow (drive.cpp fe_charge_fx_update)
    kFxDrive = 16,         // ... its Drive charge glow
    kFxJceHalo = 17,       // JCE's ground halo (SE 11: 7-11 are the cut charge's, which holding melee for JCE starts)
    kFxDtAura = 18,        // the Devil Trigger aura (SE 17)
    kFxBarrage = 19,       // combo C's mash slashes (effects.cpp): they fade when the mash loop's motion ends (ours)
};

struct SeWindow { uint16_t motion; uint8_t bit; uint16_t work; uint16_t from, to; };

// ---- the tricks (V3 M3, Vibed/Vergil/v3_moves.md "M3 design"; SE uPlayerVergil::moveAct_AirTrick_*) ----
// Changes from SE (the user, decision 4): the air trick needs no summoned sword stuck in the target; Trick Down needs no
// Devil Trigger and is on lock-on + back + trick (style), not on a buffered jump in DT.

// rPlayerParamVergil::mAirTrick (SE chartbl\pl030param; Vibed/RE/pl030param_fields.json), as constants for now
namespace trick {
// the air trick aims at the lock-on point every tick, as SE (a trailing aim, 2026-12-06, was reverted on the user's
// request 2026-12-15)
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
constexpr uint32_t kIdAirTrick = 82, kIdGrimTrick = 84, kIdTrickUp = 86, kIdTrickDown = 87, kIdTrickSide = 88;
// the lock-on + forward Trick Up row's own id (it starts Trick Up, id 86): sharing 86 with the unlocked row broke the
// unlocked one's buffered press (the user, 2026-12-07: "no unlocked trick up")
constexpr uint32_t kIdTrickUpLock = 89;
constexpr int kActAirTrick = 36, kActGrimTrick = 37, kActTrickUp = 39, kActTrickSide = 40, kActDownGround = 41, kActDownAir = 42;
// Trick Forward (ours, the user 2026-12-05: "a back+forward trick that teleports him a short distance forward"): action
// 47 (past SE's 35-46), lock-on + back then forward + style; a warp of kFwdRange cm over kFwdFrame frames toward the
// lock-on target (only its direction: the distance is fixed and he passes through enemies, the user's pick), then a
// slide easing off at kFwdSpeedMag a frame
constexpr int kActTrickForward = 47;
constexpr float kFwdRange = 300.0f, kFwdFrame = 3.0f, kFwdSpeedMag = 0.6f;
}


// ---- Judgement Cut (V3 M4; SE uPlayerVergil::cDSlashCtrl, moveAtck_Yamato_(Air_)D_Slash_*, uPlVergilShell_DSlash) ----
// SE drives the charge with LMT event group 2, which DX9 LMTs lack: src/se_events.inc (tools/make_se_events.py) has the
// windows per motion. Every attack motion has one just frame (0x18, work = the just window in frames) and then
// "release allowed" (0x19); 0x1A = charging allowed. Hold melee through an attack and release after its just frame: the
// cut (14 ground / 20 air); still holding at the just frame opens `work` frames for the just release (17 / 23), and a
// release 1 frame early is buffered. Outside an attack (idle) a release needs 90 frames of charge. The cut spawns hits
// while its motion's free0 (0x12) is on: each is a sphere at the target (Lv1: 100 cm) hitting at 10 / 15 frames (entry
// 0, Collision\pl030Shl) and 20 (the finisher, entry 3), as uPlVergilShell_DSlash with LoopColCount 2. The charge's
// effects and sounds are effects.cpp's, the cuts' cut.cpp's. Dropped with Concentration: its levels (Lv2 / Lv3 = 250 /
// 420 cm, entries 1-2 / 4-5).
namespace ds {
constexpr float kTameSeqBegin = 25.0f, kJustReserve = 1.0f, kJustFrame = 4.0f, kTameLoop = 90.0f, kJustInterval = 60.0f,
                kEffectTame = 5.0f;   // DSlash_EffectTameFrame: charge frames before the charge glow
constexpr int kChainHold = 10;   // ours: ticks melee must be held at a cut's just frame for the chain (no mashing)
constexpr float kMaxDistance = 2000.0f, kOffsetY = 150.0f, kOffsetZ = 500.0f;
constexpr float kBeginCol = 10.0f, kLoopCol = 5.0f;
constexpr int kLoopColCount = 2;
constexpr float kAirSpeedY = 6.0f, kAirGravity = -0.2f;   // both cuts (SE's just cut: 4.0 / -0.1, unused)
constexpr float kAirComboAddSpeedY = -0.3f;          // mYamato.AirComboLoop_AddSpeedY
// ours (the user, 2026-12-05: "the gravity after jdc is too fast"): the air cut's end 0x119 switches to this at its
// free2 (frame 2) instead of SE's fall gravity (pl_param[94], -1.5: from 3.5 m he hit the floor 20 ticks later at
// 32 cm a tick, mid-motion); SE StingerAir's -0.5. The fall after the motion keeps the player's own gravity.
constexpr float kAirEndGravity = -0.5f;
constexpr int kCut1Count = 4;                        // DSlash1_Count: added to the air attack count (DSlashJR_Count 0)
constexpr uint32_t kIdCut = 14, kIdCutJr = 17, kIdAirCut = 20, kIdAirCutJr = 23;
constexpr int kMotStart = 0x114, kMotCut = 0x115, kMotEnd = 0x116, kMotAirStart = 0x117, kMotAirCut = 0x118,
              kMotAirEnd = 0x119, kMotJr = 0x126, kMotAirJr = 0x127;
}

// ---- the summoned swords (V4.3: the single sword; Vibed/Vergil/v4_summons.md) ----
// SE uPlayerVergil::cSSwordCtrl (update 0x4F7970 from movePlayerBefore, checkShot 0x4F76F0 from checkBeforeAction) and
// uPlVergilShell_SummonsSword (0x518D80: setPhase 0x518270, update 0x5189C0, hitMessage 0x517790) on dmc4_hook's shells.
// A gun press (his row 'M', attr 8, in the C_GUN window) reserves a shot; it goes when the cool-down is over, from the
// next spot of SSword_Pos. The sword waits SSword_ShotFrame frames aiming at the lock-on (soft) target, then flies
// straight; the hit that sticks is its only damage; stuck, it stays SSword_StabFrame frames (4 at most in one enemy).
// Values: rPlayerParamVergil::mSSword (chartbl\pl030param; Vibed/RE/pl030param_fields.json) at sword level 2 (SE's skill
// mSSwordLv; every skill is his). Effects and sounds: swords.cpp. Not ported: the DT mirrored shot, automatic mode
// (Concentration is dropped).
namespace ss {
constexpr int kLv = 2;
constexpr float kPos[7][3] = {{-60, 200, 50}, {-110, 150, 50}, {-80, 100, 50}, {80, 100, 50}, {110, 120, 50},
                              {60, 200, 50},  {0, 135, 150}};
// ours (the user's tester, 2026-12-17: "slightly faster fire rate"; then the user: "try 7f"): level 2's 13 -> 7 frames
constexpr float kInterval[3] = {25, 18, 7}, kShotFrame = 12, kSpeed = 130, kRange[3] = {1000, 1600, 3200},
                kStabFrame[3] = {180, 360, 720}, kIdleReset = 60, kPoseFrame = 25;
constexpr int kStabMax = 4, kFirstIndex = 6;
// ours (the same request: "more accurate"; SE flies straight at where the target was): the aim leads the target by its
// speed over the aim frames (smoothed, capped: a target switch or a warp isn't a speed), and the flying sword turns up
// to kHomingTurn degrees a frame toward it while it is within kHomingCone of the sword's heading
constexpr float kLeadSmooth = 0.5f, kLeadMaxSpeed = 40.0f, kHomingTurn = 3.0f, kHomingCone = 60.0f;
constexpr int kCol[3] = {6, 22, 23}, kAtk[3] = {9, 33, 34};   // Collision\pl030Shl groups / entries by level
constexpr uint32_t kIdSword = 77;                             // his row 'M' (SE atckId)
constexpr const char* kModel = "model\\game\\wp045\\wp045_01";
}

// ---- the formations (V4.5): SE createSSwordCircle / Gale / Assault / Rain and their shells ----
// uPlVergilShell_SSwordCircle (0x514E60), _SSwordGale (0x515760), _SSwordAssault (0x5137B0), _SSwordRain (0x516BD0), at
// sword level 2 (rPlayerParamVergil::mSSword*). Each costs 1000 of the Devil Trigger gauge (pf::kDtGauge). Inputs (SE rows
// 58 / 61-64, attr 9, in the C_GUN window like the single sword; the commands' directions against the lock-on target):
// Circle = the gun held 40 frames, stick at rest, or 60 frames with the lock-on and any direction; Gale = lock-on + back
// + the gun held 20; Assault = lock-on + forward + the gun held 20; Rain = lock-on, back then forward within 15 frames,
// and a gun press with the stick still forward within 8 frames of reaching it (ours, as Trick Forward's). A Doppelganger pays from its owner's gauge. formations.cpp. Not ported:
// Gale's stuck sword, the circle kept across room changes.
namespace fm {
enum Kind : uint8_t { kNone = 0, kCircle = 1, kGale = 2, kAssault = 3, kRain = 4 };
constexpr float kCost = 1000.0f;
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
// frames through sdk/HitSlow), then they go; leaving the combo first takes them away unimpacted. Rapid Slash's marks
// live here too (SE: DT only, IAI marks; ours in human form as well: no blade, a plain hit, entry 17). Not ported: the
// shakes, the air-trick timer it gives the target.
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
constexpr uint8_t kNotInRapid = 2;   // VergilFields::rapid_melee outside DT Rapid Slash
inline bool is_rapid_slash(uint32_t id) { return id == kIdRapid || id == kIdRapidDt || (id >= kIdRapidDash && id <= kIdRapidDtEnd); }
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
    uint8_t atk_entry;    // the hit's pl030Shl.atk entry, 0 = the single sword's (ss::kAtk); the air taunt's pulls
    uint8_t fixed_dir;    // 1 = flies along `dir` as thrown, no aim (the air taunt)
    void* target;          // the enemy it aims at (lead and homing), null = none
    float target_last[3];  // its lock-on point last tick
    float target_speed[3]; // its smoothed speed, cm a frame
    float target_offset[3];// its lock-on point less its centre, at the shot (homing aims at centre + this)
};

struct FormFields {
    void* player;
    void* target;
    float frame, timer, angle, radius, speed, dist, bob;
    float pos[3];      // Circle: unused; Assault: its spot in his frame; Rain: its place above the enemy
    float dir[3];
    uint8_t kind, phase, index, form_pad;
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
VergilFields* fields_of(void* pl);   // NULL unless pl is a Vergil (another plugin's class has fields too)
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
bool lockon_yaw(void* pl, float* yaw);        // asks getLockOnTarget: a move's start only
bool held_lockon_yaw(void* pl, float* yaw);   // reads the held target: every-tick checks
float pl_param(void* player, int index, float fallback);
float fall_gravity(void* pl);
void se_speed(void* pl, VergilFields* f);
void set_atck_id(void* pl, uint32_t id);
void init_jump_begin(void* pl, int type);
void body_weight(void* pl, int32_t w);
// the coded moves' ticks: begin_tick ... window_crossed(bit) ... end_tick (helpers.cpp)
void begin_tick(void* player, VergilFields* fields);
const SeWindow* window_crossed(void* player, VergilFields* fields, uint8_t bit);
void end_tick(void* player, VergilFields* fields);
void restart_windows(VergilFields* fields);
void se_turn(void* player);                                   // SE setLockOnTargetAngle at a move's start, with our grace
void turn_grace_update(void* player, VergilFields* fields);   // ... every tick before the move's
bool melee_held(void* player);
bool gun_held(void* player);
bool lock_held(void* player);
bool pressed(void* player, uint32_t buttons);   // any of `buttons` (Button) pressed this tick
bool no_change_pending(void* player);           // no weapon change under way
bool turning(void* player);
float& vel_y(void* player);
float& acc_y(void* player);
bool landed(void* player);
bool in_action(void* player, int action);
void open_all_cancels(void* pl);
void play(void* player, int motion, uint32_t attr, float interp, float start = 0.0f, float speed = 1.0f);
void fall_after_move(void* player, float speed_y);
void footwork_or_fall(void* player, float interp);
void start_attack(void* player, uint32_t id, void (*tick)(void*, uint32_t));
float dist_xz(const float* from, const float* to);
float length3(const float* vector);
void offset_by_yaw(const float* origin, float yaw, const float* offset, float out[3]);
const float* unit_pos(void* unit);
uint32_t seed_for(void* player, uint32_t salt);
// his unit not drawn (cUnit +4 UATTR_DRAW) while any reason holds: JCE hides him between its dash and its finish, the
// Doppelganger is hidden while put away; each sets / clears its own bit and neither undoes the other
enum HideReason : uint8_t { kHideJce = 1, kHidePutAway = 2 };
void set_hidden(void* player, uint8_t reason, bool hidden);
bool hidden_for(void* player, uint8_t reason);
// a shell's one-shot sound at its place now (not following it: a sound following a unit keeps reading the unit, and a
// shell can be deleted before the sound ends; 2026-12-13, the joint-follow crash), in his style bank
void shell_sound_here(dmc4_shell shell, void* player, int id);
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
// the game's lock-on pick (API 24 lockon_pick, getLockOnTarget): lock = the lock-on's target (false: only one already
// held), soft = also the long-range soft target. It picks as it goes: a move's start, not every tick (lockon_current)
struct LockPick {
    void* unit = nullptr;
    float point[3] = {};    // its lock-on point (game cm)
    float distance = 0.0f;  // its distance to him (cm)
    explicit operator bool() const { return unit != nullptr; }
};
LockPick lock_pick(void* player, bool lock, bool soft);
uint32_t rnd_next(uint32_t& s);
float rnd_unit(uint32_t& s);

// ---- se_events.cpp ----
const SeWindow* se_window(uint32_t motion, uint8_t bit, float frame);   // the window holding `frame`
// the first window that any frame in [since, frame] fell in (frames stepped over at high motion speed count)
const SeWindow* se_window_since(uint32_t motion, uint8_t bit, float frame, float since);
int se_work(uint32_t motion, uint8_t bit);
float se_begin(uint32_t motion, uint8_t bit);

// ---- tricks.cpp ----
void trick_point(void* pl, VergilFields* f, bool first, float out[3]);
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
void doppel_destroy(VergilFields* fields);   // plugin.cpp destroy: his clone goes with him
bool clone_hidden(void* pl);
void air_trick(void* pl);
void grim_trick(void* pl);   // action 37: the air trick to a Grim Grip (tricks.cpp)
void trick_up(void* pl);   // tricks.cpp (declared with doppel.cpp's for the slot table)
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
void cut_tick(void* pl, uint32_t id);
bool cut_begin(void* pl, VergilFields* f);

// ---- effects.cpp ----
void motion_effects_update(void* pl, VergilFields* f);   // his SE motion effects (slash trails), each tick
void ds_charge_fx_update(void* pl, VergilFields* f);   // the cut charge's glow and its perfect-timing cue, each tick
void shell_fx(dmc4_shell s, int id, bool follow, uint32_t group = 0);   // group 0 = the base variant
void player_fx(void* pl, int id);

// ---- swords.cpp ----
void ss_spot(void* pl, int i, float out[3]);
void sword_aim(dmc4_shell shell, SwordFields* sword, float dt);   // dt 0 at the spawn
// a shell aimed at `point` (NULL: along his facing): direction out, the shell turned to it (swords.cpp)
void shell_aim_at(dmc4_shell shell, void* player, const float* point, float direction[3]);
void sword_update(dmc4_shell s, void* fp, float dt);
void sword_hit(dmc4_shell s, void* fp, const dmc4_shell_hit* h);
void sword_wall(dmc4_shell s, void* fp, const float*, const float*);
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
// a sword thrown at once from his frame's offset along `direction` (world, unit), hitting with pl030Shl.atk `atk_entry`
void ss_throw(void* pl, const float offset[3], const float direction[3], int atk_entry);

// ---- combob.cpp ----
void mark_update(dmc4_shell s, void* fp, float dt);
void combob_on_hit(void* pl, void* enemy);

// ---- slots.cpp ----
int __fastcall battle_footwork(void*, void*);
void __fastcall long_weapon_change(void* pl, void*);
bool __fastcall double_jump_begin(void* pl, void*);   // slot 142 checkWJumpBegin: the double jump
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
constexpr uint32_t kIdFirst = 53, kIdLast = 76;   // his Force Edge attacks (SE's ids, MoveDef rows and coded moves)
constexpr uint32_t kIdComboA1 = 53, kIdComboA3 = 55, kIdComboB1 = 56;
constexpr uint32_t kIdComboBLoop = 57;   // SE moveAtck_FE_B_Combo_1: the mashed spin (MoveDef move 57)
constexpr uint32_t kIdHelm = 60, kIdHighTime = 61, kIdHighTimeJump = 62, kIdRoundTrip = 63, kIdRoundTripAir = 64,
                   kIdStinger = 68, kIdStingerAir = 70, kIdStingerDt = 72, kIdStingerAirDt = 74, kIdDrive = 75,
                   kIdOverDrive = 76, kIdMillionStab = 0x86,
                   kIdMillionStabEnd = 0x87;   // the A combo's Million Stab / its finish (MoveDef hand-offs)
inline bool is_force_edge_attack(uint32_t id) { return id >= kIdFirst && id <= kIdLast; }
}
void register_force_edge();   // its rows and ticks (plugin init)
void fe_combo_b_steer(void* pl);   // forceedge.cpp: the B combo's spin steers
void starfall_reflect_update(void* pl, VergilFields* fields);
// beowulf.cpp: the bounce off a wall run (Beowulf's wall attack): after `target` (an enemy, or null), else along the
// unit `direction`
void wall_bounce(void* pl, VergilFields* fields, void* target, const float* direction);
// beowulf.cpp: Starfall off a wall run (Beowulf's wall attack when the bounce's upward kick wouldn't fit): its dive at
// once, at the lock-on's target when `aim`, else along his facing
void wall_dive(void* pl, VergilFields* fields, bool aim);   // beowulf.cpp: the bounce follows its enemy
void air_taunt_update(void* pl, VergilFields* fields);
void wall_run_update(void* pl, VergilFields* fields);         // wallrun.cpp: his wall run on a jump press at a wall
void register_wall_run();         // slots.cpp: DMC5's air taunts on a taunt press in the air
// Round Trip (roundtrip.cpp)
void register_round_trip();
void register_drive();
void register_beowulf();   // Beowulf's rows and ticks (beowulf.cpp)
void kick13_tick(void* pl, uint32_t id);
void bw_jump_redirect(void* pl);   // beowulf.cpp: the Beowulf jump (actions 44 / 45)
void bw_jump_begin(void* pl);
void bw_jump_air(void* pl);
void bw_damage_update(void* pl, VergilFields* f);   // beowulf.cpp: the just release's x1.5, every tick
void bw_uv_update(void* pl, VergilFields* f);   // beowulf.cpp: the gauntlets' glow scroll, every tick
void player_fx_joint(void* pl, int index, int joint, int id);   // effects.cpp: list 0x39 #index on a joint (id >= 0: registered)
void player_fx_end(void* pl, int id);
void motion_effect(void* pl, uint16_t work);   // effects.cpp: a motion-effect element by its work value
void* player_fx_path(void* pl, const char* path, int id);   // effects.cpp: an .efl by path following him
// effects.cpp: following him, registered under id (-1: not); ground = only the records of the ground's material
// (SE's setEffectConst with getEfctMtrlFlg: the stone dust / water splash / ... variants of a landing)
void player_fx_reg(void* pl, int index, int id, bool ground = false, uint32_t group = 0);
void player_fx_kill(void* pl, int id);
void player_fx_stay(void* pl, int index, const float* pos3, const float* quat4, int id, uint32_t group = 0);   // placed
void unit_fx(void* unit, int index, uint32_t group = 0);   // following another unit (an enemy)
void model_fx(void* pl, void* model, int index, int id, uint32_t group = 0);   // following a model of his
// Judgement Cut End (jce.cpp): its row, tick and shells; jce_start = SE's same-time push into it (drive.cpp)
constexpr uint32_t kIdJce = 31;
void register_jce();

// ---- DMC5 moves (dmc5.cpp: Void Slash's rift, the DMC5 moves' Judgement Cut windows and motion effects) ----
constexpr int kEffectLine = 0x14;   // the effects' unit move line (effects.cpp, dmc5.cpp)
struct Dmc5FxTrigger { uint16_t key; uint16_t frame; uint16_t work; };   // key = dmc5_motion_key's
extern const SeWindow kDmc5Windows[];
extern const int kDmc5WindowCount;
extern const Dmc5FxTrigger kDmc5Fx[];
extern const int kDmc5FxCount;
// the Flying Swallow's Judgement Cut keys (wallrun.cpp, windows in se_events.cpp): past any bank << 8 | block, apart
// from dmc5.cpp's 0xD000 range
constexpr uint16_t kJdcKeyDive = 0xE090, kJdcKeySlash = 0xE091, kJdcKeyFall = 0xE092;
uint32_t wall_run_jdc_key(void* pl);   // its key while the dive / slash / the fall after it is on, else 0
uint32_t dmc5_motion_key(void* pl);   // a DMC5 move's key (by attack id) while he plays it, else motion_word
void dmc5_update(void* pl, VergilFields* f);
void register_dmc5();
// dodge.cpp: the perfect dodge (DT, the Concentration stand-in count, dmc4_hook's slow time)
void register_dodge();
int doppel_camera_focus(void* player, float* points, int max, void* user);
uint32_t fields_checksum(void* player, const void* fields_memory, void* user);   // dodge.cpp: netplay's compare
// hud.cpp: his SE HUD on Dante's cockpit (dmc4_hook API 20 api->hud; Vibed/Vergil/hud.md)
void register_hud();
void hud_forget(void* player);   // plugin.cpp destroy: drop the player's HUD state
void jce_tick(void* pl, uint32_t id);
void jce_show(void* pl, VergilFields* f);
namespace bw {
constexpr uint32_t kIdLeftStraight = 0x20, kIdRightBody = 0x21, kIdHyakuretsu = 0x24, kIdWhirlwind = 0x25,
                   kIdStarfall = 0x27, kIdStraight = 0x28, kIdKick13 = 0x29, kIdLunar = 0x2C, kIdLunarAir = 0x2D,
                   kIdLunarAirDt = 0x2E, kIdLunarDt = 0x2F, kIdRisingSun = 0x31, kIdRisingDragon = 0x32,
                   kIdDivine = 0x33, kIdDivineMax = 0x34;
// ours (the user, 2026-12-14): Rising Sun, DT Lunar Phase's double-kick finisher (0x356) as a move of its own on
// lock-on + back, forward + melee, ground and air (kIdRisingSun above is SE's Beast Uppercut, a misnomer)
constexpr uint32_t kIdRisingSunKick = 92;
}
// Drive and Over Drive (drive.cpp)
// every tick: style pressed with melee held: the Trick Up wind-up / trick-window pushes and SE's same-time pushes into
// Over Drive, Kick 13 and Judgement Cut End
void same_time_push(void* pl, VergilFields* f);
bool over_drive_possible(void* player, const VergilFields* fields);   // Force Edge held, not thrown, landed, not in Drive / Over Drive
// Round Trip's charge effects / sounds on the held sword (roundtrip.cpp; fe_charge_fx_update calls it)
void round_trip_charge_fx_update(void* player, VergilFields* fields);
void round_trip_update(void* pl, VergilFields* f);  // every tick: the thrown sword's clock and the recall
int held_weapon(void* pl);                          // the held short weapon's id (10 with a hook before API 16)
void place_weapons(void* pl, VergilFields* f);      // each tick (slot 146): the Yamato, Force Edge, a change's effects
void weapon_change(void* pl);                       // slot 147: the change buttons (SE's rules)
void weapon_change_gate_off(void* pl);
void* force_edge_model(void* pl);   // weapons.cpp: Force Edge's attached model, NULL if none
void fe_charge_fx_update(void* pl, VergilFields* f);   // drive.cpp, each tick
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
