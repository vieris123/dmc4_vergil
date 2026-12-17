// slots.cpp: his vtable slots (DX9 Dante's numbering), his rows and actions.
#include "vergil.hpp"

namespace {

// a slot function as the game calls it: __fastcall with the unused edx = thiscall's registers and stack cleanup
template <typename Result, typename... Args>
Result call_slot(uintptr_t function, void* player, Args... args) {
    using Fn = Result(__fastcall*)(void*, void*, Args...);
    return reinterpret_cast<Fn>(function)(player, nullptr, args...);
}
// the slot his class replaced (the hook's defaults: uPlayer's, plus what his base class gives)
template <typename Result, typename... Args>
Result call_base_slot(int slot, void* player, Args... args) {
    return call_slot<Result>(api->players->base_slot(character, slot), player, args...);
}
// uPlayer's own slot (not his base class's)
template <typename Result, typename... Args>
Result call_player_slot(int slot, void* player, Args... args) {
    return call_slot<Result>(api->players->player_slot(slot), player, args...);
}

// SE uPlayerVergil::poseMotionTblRockon (0x12439F8): the lock-on stance motions, 6 directions x 7 (his bank 2)
const int kPoseRockon[6][7] = {
    {0x209, 0x209, 0x209, 0x209, 0x209, 0x209, 0x209}, {0x217, 0x217, 0x217, 0x217, 0x217, 0x217, 0x217},
    {0x228, 0x228, 0x228, 0x228, 0x228, 0x228, 0x228}, {0x210, 0x210, 0x210, 0x210, 0x210, 0x210, 0x210},
    {0x221, 0x221, 0x221, 0x221, 0x221, 0x221, 0x221}, {0x202, 0x202, 0x202, 0x202, 0x202, 0x202, 0x202},
};
constexpr uintptr_t kPoseTable = 0x16DC;          // mPose's stance motion table (pointer)
constexpr float kStanceLimit = 1.2217305f;        // +-70 degrees (pf::kPoseMinRad / kPoseMaxRad)

constexpr int32_t kGilgamesh = 5;                 // Dante's Gilgamesh in pf::kEnableShortId (his class still carries it)

} // namespace

// 106 getBattleFootworkMotionNo (SE 173): by the held weapon (weapons.cpp). DX9's setActionFootwork 0x7AA2C0 calls
// uPlayer's own (0xFFFF) directly, so nothing asks this slot yet; his idle / walk / stance follow the weapon through
// the class motion callback (weapons.cpp weapon_motion)
int __fastcall battle_footwork(void* pl, void*) { return battle_footwork_motion(pl); }

// 140 setupLongWeaponChange (SE 214): the base's, then his stance table and its +-70 degree limit
void __fastcall long_weapon_change(void* pl, void*) {
    call_base_slot<void>(140, pl);
    at<const void*>(pl, kPoseTable) = kPoseRockon;
    at<float>(pl, pf::kPoseMinRad) = -kStanceLimit;
    at<float>(pl, pf::kPoseMaxRad) = kStanceLimit;
}

// 142 checkWJumpBegin (SE 216 is uPlayer's 0x803880): the double jump (JUMP_MODE_NORM_W_LO), allowed up to the action
// table's wJumpCnt. SE Vergil has no double jump; ours runs Dante's table (one), so wherever an air move opened C_JUMP (SE opens it
// for the enemy step: Starfall's dive 21-25, the air combos) a jump press gave Dante's double jump (the user, 2026-12-06:
// "normal jump cancels starfall ... that shouldn't happen"). Refused: no double jump, as SE. The enemy step
// (checkEmJumpBegin) is tried before this slot and reads no window; the wall jump (checkWallJumpBegin) is its own check.
bool __fastcall double_jump_begin(void*, void*) {
    return false;
}

// 150 checkJumpBegin: Dante's (the jump, the lock-on jumps), without its Gilgamesh jump. With Gilgamesh held (+0x1DC0
// mWeaponCtrl's held sword = 5, from Dante's loadout his class still carries) and checkHaveGmJump, Dante's 0x7B8570 makes
// the jump setAction(42), his GilgameshRollingBegin; 42 is Vergil's Trick Down air, so a jump played it ("neutral jump
// does an instant Trick Down", 2026-12-04, back whenever Gilgamesh was the held weapon). The held sword is moved off 5
// for the call (only that branch reads it there). uPlayer's slot 150 is a stub (returns 0): the jump is per class.
bool __fastcall jump_begin(void* pl, void*) {
    int32_t& held = at<int32_t>(pl, pf::kEnableShortId);
    const int32_t keep = held;
    if (held == kGilgamesh) held = -1;
    const bool jumped = call_base_slot<bool>(150, pl);
    held = keep;
    if (jumped) bw_jump_redirect(pl);   // with Beowulf the neutral / forward / back jump is his flip (SE checkJumpBegin)
    return jumped;
}

// 147 checkBeforeAction (SE 224): a released Judgement Cut first (SE checkBeforeAction_DSlash), then uPlayer's (dash,
// holy action, weapon change), without Dante's style actions
bool __fastcall before_action(void* pl, void*) {
    weapon_change(pl);   // before the base's checkWeaponChange (SE's rules, the backward button)
    if (VergilFields* fields = fields_of(pl)) ss_check_shot(pl, fields);
    if (cut_begin(pl, fields_of(pl))) return true;
    return call_player_slot<bool>(147, pl);
}

// ours (the user, 2026-12-14: "next is air taunt", then "should only keep the sword throw taunt", then "add the
// projectiles, fix the post-throw gravity and make it face lockon target"): DMC5's air sword throw taunt
// (pl0800_Provoke_1_Air, pl030_dmc5.lmt block 6, MoveDef vergil_dmc5_air_taunt_1, attack 0x8E; the other one, _2_Air,
// block 7, was dropped). DX9's taunt is ground only (uPlayer::checkProvoke 0x803E40 wants mActStat stand and C_CHOUHATSU
// open; moveActProvoke ends in footwork), so a taunt press in the air starts it here: from a jump or a fall, or from an
// air move whose taunt window (C_CHOUHATSU) is open. Until the throw he turns to the lock-on target while a lock-on is
// held, else keeps his facing ("it should only turn to face the enemy when locked on, not straight up homing"). He hangs
// until the throw (a stage's own gravity doesn't move him in an attack: the vertical speed is driven here), throws
// kThrowCount summoned swords on the clip's release (its left hand fastest at frame 26: DMC5's dump, 1:1 in the LMT; the
// count and the places are ours, no DMC5 source found) at a fixed angle (leaning toward a held lock-on target by up to
// kThrowCone), kThrowPitch below his facing ("should fire at a
// fixed angle"), whose hits pull the enemy toward him as dmc4_hook's Lucifer air throw's (pl030Shl.atk 24, knock type 2),
// then falls with the player's gravity, which the fall after the move keeps. Not ported: the ground taunt's style / DT
// gain (moveActProvoke's addComboGauge; no plugin call)
constexpr uint32_t kAirTaunt = 0x8E;
constexpr float kAirTauntGravity = -0.04f;   // cm a tick added a tick until the fall: a hang
constexpr float kAirTauntMaxFall = 1.5f;     // cm a tick
constexpr float kAirTauntRelease = 26.0f;    // the throw
constexpr float kAirTauntFall = 30.0f;       // the player's gravity from here, to his terminal speed
constexpr int kParamDownMaxSpeed = 103;      // pl_param[103] mDownMaxSpd (-45; beowulf.cpp's too)
constexpr int kThrowCount = 3;
constexpr float kThrowOffsets[kThrowCount][3] = {{-45, 145, 45}, {-65, 125, 25}, {-80, 105, 5}};   // at his left hand
constexpr float kThrowPitch = 0.43633231f;   // 25 deg below his facing
constexpr int kThrowAtk = 24;                // pl030Shl.atk SS-taunt-pull (tools/patch_atk.py)
constexpr float kThrowCone = 0.34906585f;    // 20 deg: with a lock-on held, each sword leans toward the target that far
                                             // at most ("some slight tracking in a cone when locked on"); no homing

// `fixed` turned toward `toward` (both unit), by at most `cone` radians, into `out` (unit)
static void lean_into_cone(const float fixed[3], const float toward[3], float cone, float out[3]) {
    float cosine = fixed[0] * toward[0] + fixed[1] * toward[1] + fixed[2] * toward[2];
    cosine = cosine > 1.0f ? 1.0f : (cosine < -1.0f ? -1.0f : cosine);
    const float angle = std::acos(cosine);
    if (angle <= cone) { for (int axis = 0; axis < 3; ++axis) out[axis] = toward[axis]; return; }
    // the part of `toward` square to `fixed`, then cos / sin of the cone along the two
    float side[3];
    for (int axis = 0; axis < 3; ++axis) side[axis] = toward[axis] - fixed[axis] * cosine;
    const float side_length = length3(side);
    if (side_length < 1e-5f) { for (int axis = 0; axis < 3; ++axis) out[axis] = fixed[axis]; return; }   // straight behind
    for (int axis = 0; axis < 3; ++axis)
        out[axis] = fixed[axis] * std::cos(cone) + side[axis] / side_length * std::sin(cone);
}
constexpr int kCancelTaunt = 5;              // mMotCncl[C_CHOUHATSU]
constexpr int kCancelTrick = 6;              // mMotCncl[C_GUN]: his trick window
// ours (tester feedback via the user, 2026-12-15: "Air Taunt requires Vergil to have an idle status, hence why I had to
// Enemy Step"): the converted air moves never open C_CHOUHATSU, so an air move also takes the taunt wherever its trick
// window is open (mStat 2 with the cancel gate on, as the style + melee cancels in drive.cpp)
static bool air_move_cancel_open(void* pl) {
    const auto window_open = [pl](int category) { return at<int>(pl, pf::kMotCncl + category * 0x2C + 4) == 2; };
    return window_open(kCancelTaunt) || (at<uint8_t>(pl, pf::kCancelGate) && window_open(kCancelTrick));
}
void air_taunt_update(void* pl, VergilFields* fields) {
    const uint32_t attack = at<uint32_t>(pl, pf::kAtckId);
    if (in_action(pl, kActAttack) && attack == kAirTaunt) {
        const float now = frame(pl);
        float target_yaw;
        if (now < kAirTauntRelease && held_lockon_yaw(pl, &target_yaw)) rotate_request(pl, target_yaw, trick::kTurnLockOn);
        if (now - delta(pl) < kAirTauntRelease && now >= kAirTauntRelease) {
            const float yaw = at<float>(pl, pf::kRotNow);
            const float direction[3] = {std::sin(yaw) * std::cos(kThrowPitch), -std::sin(kThrowPitch),
                                        std::cos(yaw) * std::cos(kThrowPitch)};
            float target[3];
            const bool locked = api->players->lockon_current(pl, target) != 0;
            for (const auto& offset : kThrowOffsets) {
                float aimed[3] = {direction[0], direction[1], direction[2]};
                if (locked) {
                    float spawn[3], toward[3];
                    offset_by_yaw(unit_pos(pl), yaw, offset, spawn);
                    for (int axis = 0; axis < 3; ++axis) toward[axis] = target[axis] - spawn[axis];
                    const float toward_length = length3(toward);
                    if (toward_length > 1e-3f) {
                        for (int axis = 0; axis < 3; ++axis) toward[axis] /= toward_length;
                        lean_into_cone(direction, toward, kThrowCone, aimed);
                    }
                }
                ss_throw(pl, offset, aimed, kThrowAtk);
            }
        }
        if (now >= kAirTauntFall) {   // the attack doesn't integrate acc_y: his fall is driven here too
            vel_y(pl) += fall_gravity(pl) * delta(pl);
            const float terminal = pl_param(pl, kParamDownMaxSpeed, -45.0f);
            if (vel_y(pl) < terminal) vel_y(pl) = terminal;
            acc_y(pl) = fall_gravity(pl);   // kept by the fall after the move
        } else {
            vel_y(pl) += kAirTauntGravity;
            if (vel_y(pl) < -kAirTauntMaxFall) vel_y(pl) = -kAirTauntMaxFall;
            acc_y(pl) = 0.0f;
        }
        return;
    }
    if (!pressed(pl, kBtnTaunt) || api->players->is_land(pl)) return;
    const int action = at<int>(pl, pf::kAction);
    const bool airborne_idle = action == kActJump || action == kActJumpAir || action == kActFall || action == kActSideJump ||
                               action == kActEnemyStep || action == kActBwJump || action == kActBwJumpAir;
    if (!airborne_idle && !(action == kActAttack && air_move_cancel_open(pl))) return;
    api->players->set_action_atck(pl, kAirTaunt);
}

// 160 setProvokeMtn (SE 240): his taunts by style rank (bank 0 blocks 150-153, 158, 166)
void __fastcall taunt(void* pl, void*) {
    VergilFields* fields = fields_of(pl);
    const uint32_t pick = fields ? fields->taunts++ & 1 : 0;
    const float rank_value = api->game->style_rank();
    const int rank = rank_value >= 0.0f && rank_value < 8.0f ? static_cast<int>(rank_value) : -1;   // E D C B A S SS SSS = 0-7
    int motion = 150;
    if (rank >= 0 && rank <= 2) motion = 150 + pick;
    else if (rank == 3 || rank == 4) motion = 152 + pick;
    else if (rank == 5 || rank == 6) motion = pick ? 166 : 158;
    else if (rank == 7) motion = 158;
    api->players->set_motion(pl, motion, 0, 10.0f, 0.0f, 1.0f);
}

// 164 moveActFlipped (SE 247) / 166 moveActFlip (SE 249): his Yamato forms 0x101 / 0x102, then back to footwork
void flip_step(void* pl, int motion, float footwork_interp) {
    int& phase = at<int>(pl, pf::kPhase);
    if (phase == 0) {
        clear_speed(pl);
        api->players->set_motion(pl, motion, 4, 3.0f, 0.0f, 1.0f);
        ++phase;
    } else if (phase == 1 && motion_end(pl)) {
        api->players->set_action_footwork(pl, footwork_interp, 1);
    }
}
void __fastcall flipped(void* pl, void*) { flip_step(pl, 0x101, 9.0f); }
void __fastcall flip(void* pl, void*) { flip_step(pl, 0x102, 10.0f); }

// 165 moveActFlippedAir (SE 248, uPlayerVergil 0x4E7AD0): an air attack bounced off a guard (uPlayer::reverseMessage
// sets action 30). Dante's version takes its speeds from his own parameter block (+0x1EA8), which Vergil's object
// doesn't fill: he stopped in mid-air and stayed in action 30 for good (the user, 2026-12-13, Bianco Angelo's shield).
// SE's: motion 29, knocked back against his facing with rPlayerParamVergil::mBase AirFlipped_*, steered by the stick
// (uPlayer::adjustJumpSpeed(-1): the jump table's control), until he lands. SE's replay of the motion from frame 44 on
// free0 >= 2 never fires (SE's motion 29 has no free0), so it isn't ported.
namespace air_flip {
constexpr float kSpeedY = 14.5f, kAddY = -0.85f, kSpeedXZ = 4.0f, kAddXZ = -0.05f;
constexpr int kMotion = 29, kJumpTypeBack = 2;
// the jump table pf::kJumpData: 36-byte entries [mode][5 types], the control at +32 (uPlayer::adjustJumpSpeed 0x7ACCE0)
constexpr int kJumpEntrySize = 36, kJumpTypes = 5, kJumpControl = 32;
constexpr float kControlFallback = 2.125f;   // the B type's control in Dante's jump table
}
void __fastcall flipped_air(void* pl, void*) {
    using namespace air_flip;
    int& phase = at<int>(pl, pf::kPhase);
    if (phase == 0) {
        clear_speed(pl);
        api->players->set_motion(pl, kMotion, 5, 3.0f, 0.0f, 1.0f);
        set_jump_stat(pl, false);
        const float back_angle = at<float>(pl, pf::kRotTarget) + 3.14159265f;
        at<float>(pl, pf::kJumpAng) = back_angle;
        at<int>(pl, pf::kJumpType) = kJumpTypeBack;
        at<int>(pl, pf::kJumpMode) = 0;
        vel_y(pl) = kSpeedY;
        acc_y(pl) = kAddY;
        at<float>(pl, pf::kMoveVel) = kSpeedXZ;
        at<float>(pl, pf::kMoveAcc) = kAddXZ;
        api->players->calc_speed_xz(pl, back_angle);
        ++phase;
        return;
    }
    if (phase != 1) return;
    if (landed(pl)) {
        api->players->set_action_land(pl);
        return;
    }
    if (at<uint32_t>(pl, pf::kStickLevel) != 0) {
        const uint8_t* table = at<const uint8_t*>(pl, pf::kJumpData);
        const int type = at<int>(pl, pf::kJumpType), mode = at<int>(pl, pf::kJumpMode);
        const float control =
            table && type >= 0 && type < kJumpTypes && mode >= 0
                ? *reinterpret_cast<const float*>(table + kJumpEntrySize * (type + kJumpTypes * mode) + kJumpControl)
                : kControlFallback;
        const float move_angle = at<float>(pl, pf::kMoveAngle), step = control * delta(pl);
        at<float>(pl, pf::kPos) += std::sin(move_angle) * step;
        at<float>(pl, pf::kPos + 8) += std::cos(move_angle) * step;
    }
    api->players->calc_speed_xz(pl, at<float>(pl, pf::kJumpAng));
}


// SE uPlayerVergil::isEnableColBit 0x4EAA00, asked by the hook before a hit slot of his motion turns on (DX9's
// uCollisionMgr::move never asks; dmc4_hook API 23 hit_slot_filter). Ids rather than SE's grip check: our attacks keep
// running with the weapon they started with after a switch, and the ids are each weapon's own.
// - Force Edge's moves (53-76): slots 3-5 below Concentration level 2, 6-8 from it. Concentration is fixed at level 2
//   (the user, V6), so 6-8. Without this both sets fired and every Force Edge hit landed twice.
// - DT Rapid Slash (29; ours also its dash hand-off 0x84) before its end motion 298 (0x12A): slots 0, 1 and 8 only while
//   melee has been held since it started (SE mActFlag[1], the Rasen Tensho follow-up's hold).
// - Outside attacks (action 12): slot 3 only after combo A's air trick (SE mIsAirTrickAfterComboA; that case isn't
//   ported, design change 8), so never.
namespace col_bit {
constexpr int kSlotAfterAirTrick = 3;                         // outside attacks
constexpr int kSlotForceEdgeLowFirst = 3, kSlotForceEdgeLowLast = 5;   // Force Edge below Concentration level 2
constexpr int kSlotRapidHeld[] = {0, 1, 8};                   // DT Rapid Slash's held-melee slots
}
namespace {
bool in_dt_rapid_slash(uint32_t id) { return id == cb::kIdRapidDt || id == cb::kIdRapidDtDash || id == cb::kIdRapidDtEnd; }
}

void rapid_melee_update(void* pl, VergilFields* fields) {
    const bool in_rapid = in_action(pl, kActAttack) && in_dt_rapid_slash(at<uint32_t>(pl, pf::kAtckId));
    const bool melee = melee_held(pl);
    if (!in_rapid) {
        fields->rapid_melee = cb::kNotInRapid;
    } else if (fields->rapid_melee == cb::kNotInRapid) {
        fields->rapid_melee = melee ? 1 : 0;
    } else if (!melee) {
        fields->rapid_melee = 0;
    }
}

int hit_slot_allowed(void* pl, int slot) {
    if (!in_action(pl, kActAttack)) return slot != col_bit::kSlotAfterAirTrick;
    const uint32_t id = at<uint32_t>(pl, pf::kAtckId);
    if (fe::is_force_edge_attack(id)) {
        if (slot >= col_bit::kSlotForceEdgeLowFirst && slot <= col_bit::kSlotForceEdgeLowLast) return 0;
        return 1;   // 6-8: level 2
    }
    bool held_slot = false;
    for (const int held : col_bit::kSlotRapidHeld) held_slot = held_slot || slot == held;
    if ((id == cb::kIdRapidDt || id == cb::kIdRapidDtDash) && (int)motion_word(pl) != cb::kMotRapidDtEnd && held_slot) {
        VergilFields* fields = fields_of(pl);
        if (!fields) return 1;
        // the move started this tick (its first motion's slots rise before the plugin's next tick): melee now
        if (fields->rapid_melee == cb::kNotInRapid) return melee_held(pl);
        return fields->rapid_melee;
    }
    return 1;
}

void __fastcall move_player_before(void* pl, void*) {
    call_base_slot<void>(146, pl);
    weapon_change_gate_off(pl);   // switching on every tick; the running attack stays drawn with its weapon (weapons.cpp)
    if (VergilFields* fields = fields_of(pl)) {
        ++fields->ticks;   // seed_for's clock
        rapid_melee_update(pl, fields);
        ds_update(pl, fields);
        ds_charge_fx_update(pl, fields);
        ss_update(pl, fields);
        turn_grace_update(pl, fields);
        fe_combo_b_steer(pl);
        starfall_reflect_update(pl, fields);
        air_taunt_update(pl, fields);
        wall_run_update(pl, fields);
        bw_damage_update(pl, fields);
        bw_uv_update(pl, fields);
        motion_effects_update(pl, fields);
        dmc5_update(pl, fields);
        round_trip_update(pl, fields);
        // a melee hold during Over Drive / Drive blocks Round Trip until melee is let go (check_atck_sub); cleared after
        // the release tick: command 30 fires on the release itself (mBtnRel)
        const uint32_t atck = at<uint32_t>(pl, pf::kAtckId);
        if (!melee_held(pl) && !(at<uint32_t>(pl, pf::kBtnRel) & kBtnMelee)) fields->rt_drive_hold = 0;
        else if (in_action(pl, kActAttack) && (atck == fe::kIdDrive || atck == fe::kIdOverDrive)) fields->rt_drive_hold = 1;
        same_time_push(pl, fields);
        fe_charge_fx_update(pl, fields);
        dt_update(pl, fields);
        doppel_update(pl, fields);
    }
    if (at<uint32_t>(pl, pf::kAtckId) == cb::kIdCombo) at<uint8_t>(pl, pf::kFlipCancel) = 1;   // Combo B: mIsFlipCancel
    if (VergilFields* fields = fields_of(pl)) place_weapons(pl, fields);
}

// 109 initJumpBegin (SE uPlayerVergil 0x4E5440): the base's, then an enemy step (type 4) gives Trick Up back, and every
// new jump resets the pose state (mPose.stat)
constexpr int kJumpEnemyStep = 4;   // JUMP_EMJUMP_BEGIN
void __fastcall init_jump_begin_slot(void* pl, void*, int type) {
    call_base_slot<void>(109, pl, type);
    if (VergilFields* fields = fields_of(pl)) {
        if (type == kJumpEnemyStep) fields->trick_up_count = 0;
    }
    at<uint32_t>(pl, pf::kPoseStat) = 0;
}

// 153 moveActionLower: his trick actions; the rest is the base's (uPlayer's 0-34 inside it, Dante's 35-57)
bool __fastcall move_action_lower(void* pl, void*) {
    if (VergilFields* fields = fields_of(pl)) {
        fields->trick_wait = fields->trick_wait > delta(pl) ? fields->trick_wait - delta(pl) : 0.0f;
        // SE movePlayerBefore: landed (mCollMgr->mLand) and not in Trick Up itself (a ground Trick Up waits on the floor
        // for its free0). Ours keeps the ground Trick Up's count at 0 there anyway: a ground Trick Up and an air one in
        // the same air time (kept, the user's emergent-gameplay rule)
        if (api->players->is_land(pl)) fields->trick_up_count = 0;
    }
    const int action = at<int>(pl, pf::kAction);
    switch (action) {
    case trick::kActAirTrick: air_trick(pl); return true;
    case trick::kActGrimTrick: grim_trick(pl); return true;
    case trick::kActTrickUp: trick_up(pl); return true;
    case trick::kActTrickSide: trick_side(pl); return true;
    case trick::kActTrickForward: trick_forward(pl); return true;
    case trick::kActDownGround: trick_down(pl, true); return true;
    case trick::kActDownAir: trick_down(pl, false); return true;
    case kActDtOn: case kActDtOnAir: case kActDtOff: dt_action(pl, action); return true;
    case kActBwJump: bw_jump_begin(pl); return true;
    case kActBwJumpAir: bw_jump_air(pl); return true;
    }
    return call_base_slot<bool>(153, pl);
}

// 110 checkAtckSub (SE 177): uPlayer's for the attack rows (attr 0-2); his own rows below: the trick rows (attr 4:
// lock-on held, 6: not) start their actions, as SE's (and Dante's style rows) do; the summoned sword's (8) and the
// formations' (9) only reserve.
// uPlayer's (0x7AC710) is the only caller of checkAtckEtc (slot 108), for attr 0-2; checkAtck 0x803B70 checks the weapon
// and atckAs but not the etc word. So the trick rows' etc words (Trick Up 3, the air trick 19) are never asked: SE's
// "one Trick Up per air time" is trick_up_count below; SE's 19 (no air trick while melee is pressed in an attack)
// doesn't apply here.
// The Over Drive buffer (ours, 2026-12-05) is gone: a trick press with Force Edge on the ground waited up to 5 ticks for
// melee so that Over Drive (style held + melee) could take it; it broke SE's lock-off Drive spam tech (the user: "tech
// doesn't work with grace period"), so SE's same-frame rule stands (Over Drive's own inputs: drive.cpp).
namespace row_attr {
constexpr uint32_t kMelee = 0, kTrickLockOn = 4, kTrick = 6, kSword = 8, kFormation = 9;
}
bool __fastcall check_atck_sub(void* pl, void*, uint32_t* row, uint32_t yoyaku_arg) {
    // the flag is a char: checkAtck 0x803B70 sets only the low byte of its stack word (and in footwork, mActLimit 0x400,
    // not even that), so the rest is stack garbage. Read whole, unlocked Trick Up was always the buffering pass and
    // never started (the user, 2026-12-07: "no unlocked trick up"; the garbage changed with V6)
    const uint32_t yoyaku = yoyaku_arg & 0xFF;
    const uint32_t attr = row[0], row_id = row[1];
    // ours (the chain): in a cut a melee press charges the next cut, so the melee rows (combo A) don't take it. SE's
    // cut ends buffer C_NORM0 from frame 0 and open it on the just frame: the press that should charge reserved combo A,
    // which then replaced the cut exactly when the chain's window came
    if (attr == row_attr::kMelee && in_action(pl, kActAttack) && is_cut_id(at<uint32_t>(pl, pf::kAtckId)) && chain_possible(pl))
        return false;
    // ours: a melee hold that ran through Over Drive / Drive is Drive's charge, not Round Trip's (command 30 = melee held
    // 105 ticks and let go: a level 1+ Drive's release, or an early press held through Over Drive, threw the sword; the
    // user, 2026-12-12: "round trip now supersedes drive follow up")
    if ((row_id == fe::kIdRoundTrip || row_id == fe::kIdRoundTripAir) && fields_of(pl) && fields_of(pl)->rt_drive_hold)
        return false;
    if (call_player_slot<bool>(110, pl, row, yoyaku)) return true;
    if (attr == row_attr::kFormation) {   // SE rows 'N'-'Q': a formation's command (form_inputs) and its etc check reserve it
        VergilFields* fields = fields_of(pl);
        if (!fields || !fields->cmd) return false;
        const uint8_t kind = row_id == fm::kIdCircle ? fm::kCircle : row_id == fm::kIdGale ? fm::kGale
                           : row_id == fm::kIdAssault ? fm::kAssault : row_id == fm::kIdRain ? fm::kRain : fm::kNone;
        if (kind && kind == fields->cmd && form_allowed(pl, fields, kind)) {
            fields->form_reserve = kind;
            fields->cmd = fm::kNone;
            fields->ss_reserve = 0;   // the press that ended Rain's command isn't a single sword too
        }
        return false;
    }
    if (attr == row_attr::kSword) {   // SE row 'M': a gun press reserves a summoned sword (cSSwordCtrl::reserveShot); no action starts
        if (row_id == ss::kIdSword && pressed(pl, kBtnGun))
            if (VergilFields* fields = fields_of(pl)) fields->ss_reserve = 1;
        return false;
    }
    if (attr != row_attr::kTrickLockOn && attr != row_attr::kTrick) return false;
    int reserved = at<uint32_t>(pl, pf::kYoyaku) == row_id;
    if ((api->players->row_command(pl, row, &reserved) || !pressed(pl, kBtnStyle)) && !reserved) return false;
    if ((attr == row_attr::kTrickLockOn) != lock_held(pl)) return false;
    VergilFields* fields = fields_of(pl);
    if (!fields) return false;
    if (yoyaku && attr != row_attr::kTrickLockOn) {   // SE buffers the attr 5 / 6 rows; the lock-on tricks start at once
        if (!at<uint32_t>(pl, pf::kYoyaku)) at<uint32_t>(pl, pf::kYoyaku) = row_id;
        return false;
    }
    switch (row_id) {
    case trick::kIdTrickDown:
        set_atck_id(pl, trick::kIdTrickDown);
        api->players->set_action(pl, api->players->is_land(pl) ? trick::kActDownGround : trick::kActDownAir);
        return true;
    case trick::kIdTrickSide: {
        const int side = stick_side(pl);
        if (!side) return false;   // not sideways: the next rows (the air trick)
        fields->trick_right = side < 0;
        fields->trick_side_air = !api->players->is_land(pl);
        set_atck_id(pl, trick::kIdTrickSide);
        api->players->set_action(pl, trick::kActTrickSide);
        if (fields->trick_side_air) at<uint32_t>(pl, pf::kActLimit) &= ~1u;   // its action word snaps to the ground
        return true;
    }
    case trick::kIdAirTrick:
        if (trick_forward_ready(pl, fields)) {   // ours: back then forward (swords.cpp) = Trick Forward
            trick_forward_used(fields);
            fields->trick_fwd_air = !api->players->is_land(pl);
            set_atck_id(pl, 0);
            api->players->set_action(pl, trick::kActTrickForward);
            if (fields->trick_fwd_air) at<uint32_t>(pl, pf::kActLimit) &= ~1u;   // its action word snaps to the ground
            return true;
        }
        if (fields->trick_wait > 0.0f) return false;
        if (void* target = api->players->lockon_target(pl, nullptr)) {
            // SE checkAtckSub 'S': a Grim Grip (uStageSetSnatch) as the target is the Grim Trick (84, action 37)
            const bool grip = api->version >= 30 && api->game->is_kind_of(target, "uStageSetSnatch");
            set_atck_id(pl, grip ? trick::kIdGrimTrick : trick::kIdAirTrick);
            api->players->set_action(pl, grip ? trick::kActGrimTrick : trick::kActAirTrick);
            return true;
        }
        return false;
    case trick::kIdTrickUpLock:
        // back then forward is Trick Forward (the air trick row, after this one): command 7 also sees the forward half
        // (the user, 2026-12-07: "back+forward trick tends to get eaten by trick up")
        if (trick_forward_ready(pl, fields)) return false;
        [[fallthrough]];
    case trick::kIdTrickUp:
        if (fields->trick_up_count > 0 || in_action(pl, trick::kActAirTrick)) return false;
        set_atck_id(pl, trick::kIdTrickUp);
        api->players->set_action(pl, trick::kActTrickUp);
        return true;
    }
    return false;
}

// 108 checkAtckEtcSub (SE 175): a row's etc condition, asked by uPlayer's checkAtckSub for the attack rows (attr 0-2:
// the MoveDef rows and his coded moves' rows; not his trick / sword / formation rows, see check_atck_sub). SE's base: 0
// always, 1 in Devil Trigger (isDevilTrigger, DX9 slot 134); his own 12-18 below. The rest refuse: SE's 2-11 and 19
// aren't ported (19, the air trick's, is on an attr 4 row, which never asks). Dante's 108 read etc 1 as one of his own
// conditions, so the DT Rapid Slash (row 29) played without DT (2026-12-04).
bool __fastcall check_atck_etc(void* pl, void*, int id) {
    switch (id) {
    case 0: return true;
    case 1: return is_devil_trigger(pl, nullptr);
    case 19: return !in_action(pl, kActAttack) || !pressed(pl, kBtnMelee);   // never asked (above); kept as SE's
    // SE 12-18 (checkAtckEtcSub 0x4EC070): Force Edge's Round Trip out or not (rt_out), not in Over Drive / A combo 3,
    // DT; 18's max Concentration: Concentration is dropped (level 2 for good, the user's pick), so DT alone
    case 12: case 13: case 14: case 15: case 16: case 17: case 18: {
        const VergilFields* fields = fields_of(pl);
        const bool thrown = fields && fields->rt_out;   // Round Trip's sword is out (roundtrip.cpp)
        const uint32_t atck = at<uint32_t>(pl, pf::kAtckId);
        const bool devil_trigger = is_devil_trigger(pl, nullptr);
        switch (id) {
        case 12: return thrown;
        case 13: return !thrown;
        case 14: return !thrown && atck != fe::kIdOverDrive;
        case 15: return !thrown && atck != fe::kIdComboA3;
        case 16: return !thrown && atck != fe::kIdComboA3 && devil_trigger;
        case 17: return !thrown && devil_trigger;
        default: return devil_trigger;
        }
    }
    default: return false;
    }
}

// SE uPlayerVergil::actionTbl (0x1243AA0): his actions 35-46 (limit word, status word)
extern const uint32_t kActions[13 * 2] = {
    0x1001, 1, 0x4000, 0, 0x4000, 0, 0x1001, 1, 0x4000, 2, 0x3801, 1,
    0x3801, 1, 0x4000, 2, 0x4000, 0, 0x1001, 1, 0x0C08, 2, 0x0C08, 2,
    0x3801, 1,   // 47, ours: Trick Forward (Trick Side's words: on the ground or in the air)
};

// his rows (kAtckDefTbl: attr, id, level, command kind, command, weapon, style, etc, as, cancel words x 5)
// his summoned sword's row (SE row 65 'M': attr 8, the gun press, the C_GUN window like the tricks)
extern const uint32_t kSwordRow[14] = {8, ss::kIdSword, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0};
// the formations' rows (SE rows 58 / 61-64: attr 9, their commands checked by form_inputs)
extern const uint32_t kFormRows[4][14] = {
    {9, fm::kIdCircle, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
    {9, fm::kIdGale, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
    {9, fm::kIdAssault, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
    {9, fm::kIdRain, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
};

// his trick rows, registered in this order (plugin.cpp) and each put at the front of the table, so they're tried last
// first: Trick Up on lock-on + forward + style (ours, the user 2026-12-06: "put trick up on lockon-forward", as DMC5
// Vergil: DX9 command 7, Dante's Air Trick input), Trick Down (lock-on + back + style, command 8), Trick Side (lock-on +
// left / right + style: no command, check_atck_sub reads the stick), the air trick (lock-on + style in any direction, no
// command, as SE's row: DX9's command 2 refused a forward stick), then the unlocked Trick Up (style alone, attr 6).
// Windows as SE's: C_GUN; Trick Up C_JUMP (SE) or C_GUN (ours, the user 2026-12-05: "trick up can't cancel a lot of
// moves": many open the trick window but not the jump one, e.g. Starfall's dive): two cmdOr entries (bit 2), either open
// window is enough. The etc words (Trick Up 3, the air trick 0x13) are SE's and never asked (check_atck_sub).
extern const uint32_t kTrickRows[5][14] = {
    {6, trick::kIdTrickUp, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 3, 3, 0x4000005, 0x6000005, 0, 0, 0},
    {4, trick::kIdAirTrick, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0x13, 3, 0x6000001, 0, 0, 0, 0},
    {4, trick::kIdTrickSide, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
    {4, trick::kIdTrickDown, 3, 1, 8, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
    {4, trick::kIdTrickUpLock, 3, 1, 7, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x4000005, 0x6000005, 0, 0, 0},
};

// 37 hitMessage (his attack hit something; the base slot sets the hit flag): notes the enemy for the Judgement Cut's
// target (SE cLastAttackCtrl::add), then the base's. Called on the attacker with (its group, the struck group); the
// struck actor is that group's collision manager's report actor (API 24 group_actor, as uActor::damagePreMessage
// 0x4A7F30 reads it). Until 2026-12-05 this took the manager for the enemy, so last_hit never filled.
// ours (the user, 2026-12-17: Rapid Slash away from an enemy beside him went into Rasen Tensho): the move's 0-damage carry
// box (pl030.atk 36 YAMATO-sissou-c) touches enemies around him from its first frame, and any touch is the hit the dash's
// <next hit> hands off to Rasen Tensho on. In the start and the dash a touch on an enemy not within kRapidSlashCone degrees
// of his facing isn't passed to the base, so it doesn't count as the move's hit (the delay tried first, hit_from, couldn't
// tell them apart: the touch comes in the start, before the dash; dropping 0-damage hits made Rasen wait for the blade,
// which fired it far from the enemy)
constexpr float kRapidSlashCone = 60.0f;
bool rapid_slash_touch_behind(void* pl, void* enemy) {
    if (!enemy || !in_action(pl, kActAttack)) return false;
    const uint32_t attack = at<uint32_t>(pl, pf::kAtckId);
    if (attack != 28 && attack != 29 && attack != 0x82 && attack != 0x84) return false;   // the starts and dashes
    const float* own = unit_pos(pl);
    const float* other = unit_pos(enemy);
    const float toward_x = other[0] - own[0], toward_z = other[2] - own[2];
    const float distance = std::sqrt(toward_x * toward_x + toward_z * toward_z);
    if (distance < 1.0f) return false;
    const float yaw = at<float>(pl, pf::kRotNow);
    const float cosine = (toward_x * std::sin(yaw) + toward_z * std::cos(yaw)) / distance;
    return cosine < std::cos(kRapidSlashCone * 0.017453293f);
}

void __fastcall hit_message(void* pl, void*, void* group, void* other) {
    void* struck = other ? api->game->group_actor(other) : nullptr;
    if (VergilFields* fields = fields_of(pl)) {
        fields->bw_hit = 1;   // Beowulf's moves (SE mIsHitMessage): Straight's dash stops, Lunar Phase's hit effect
        void* enemy = other ? api->game->group_actor(other) : nullptr;
        combob_on_hit(pl, enemy);
        if (alive_enemy(enemy) && fields->last_hit[0] != enemy) {
            void* carried = enemy;
            for (void*& slot : fields->last_hit) {   // to the front, the rest moved back, a duplicate dropped
                void* current = slot;
                slot = carried;
                if (current == enemy) break;
                carried = current;
            }
        }
    }
    if (rapid_slash_touch_behind(pl, struck)) return;
    call_base_slot<void>(37, pl, group, other);
}

// SE uPlayerVergil::setActionUpperBdy 0x4E6710's sounds: every new action stops these (style bank: Drive's charge loop
// 0x65, Beowulf's 0x79 / 0x7C / 0x7F / 0x82, and 0x398 / 0x394, whatever plays them); leaving an attack that is or was
// Judgement Cut End (31) plays style 0x1A0 (msse 450 zettou_KEY_OFF) where he is and core 0x2BB (msse 499 STP_VOICE, cuts
// his voice); leaving action 23 (the taunt: SE re-enables his weapons there) plays 0x2BB
namespace {
constexpr int kStopOnNewAction[] = {0x398, 0x65, 0x394, 0x79, 0x7C, 0x7F, 0x82};
constexpr int kSoundJceKeyOff = 0x1A0, kSoundStopVoice = 0x2BB;
void action_change_sounds(void* pl) {
    for (const int sound_id : kStopOnNewAction) stop_loop_sound(pl, kBankStyle, sound_id);
    const int old_action = at<int>(pl, pf::kActionOld);   // the base's setActionUpperBdy has just written it
    if (old_action == kActAttack) {
        if (at<uint32_t>(pl, pf::kAtckId) == kIdJce || at<uint32_t>(pl, pf::kAtckIdOld) == kIdJce) {
            play_sound(pl, kBankStyle, kSoundJceKeyOff, nullptr, -1, &at<float>(pl, pf::kPos));
            play_sound(pl, kBankCore, kSoundStopVoice);
        }
    } else if (old_action == kActTaunt) {
        play_sound(pl, kBankCore, kSoundStopVoice);
    }
}
} // namespace

// 102 setActionUpperBdy (every action change; setActionAtck runs it too): the base's, then SE's mSetActionClearSpeed
// (uPlayerSE::setActionUpperBdy): after Trick Side / Trick Down the next action starts with no velocity and no move speed
void __fastcall set_action_upper(void* pl, void*, int action) {
    call_base_slot<void>(102, pl, action);
    action_change_sounds(pl);
    at<uint8_t>(pl, pf::kFlipCancel) = 0;   // mIsFlipCancel: SE's setActionUpperBdy clears it (Combo B sets it again)
    // Beowulf's effect (Starfall's dive glow, Kick 13's, the charge glow) ends with the action, as SE's
    // setActionUpperBdy ends the charge: the registration alone (EFCT_TYPE_ERASE_RESET) left Starfall's glow on after a
    // jump cancel (the user, 2026-12-05). A move registers its own after this (its phase 0 runs later in the tick)
    player_fx_kill(pl, kFxBeowulfGlow);
    player_fx_kill(pl, kFxJce);       // Judgement Cut End's (SE EFCT_TYPE_ERASE_ACT_CHG)
    player_fx_kill(pl, kFxJceHalo);   // and its ground halo (SE id 11, also ERASE_ACT_CHG): it stayed on after a trick
                                      // cancel (the user, 2026-12-06)
    VergilFields* fields = fields_of(pl);
    if (!fields) return;
    fields->dt_effect_fix = 0;   // SE setActionUpperBdy clears mDevilEffectFix
    fields->bw_charging = 0;     // ... and ends Beowulf's charge (its gauntlet glow stops scrolling at the charge's speed)
    jce_show(pl, fields);        // Judgement Cut End hid him: any action change shows him again
    if (fields->clear_on_action) {
        fields->clear_on_action = 0;
        clear_speed(pl);
        at<float>(pl, pf::kMoveVel) = 0.0f;
    }
}

extern const dmc4_player_slot kSlots[] = {
    {37, reinterpret_cast<void*>(&hit_message)},
    {85, reinterpret_cast<void*>(&dt_enabled)},
    {134, reinterpret_cast<void*>(&is_devil_trigger)}, {137, reinterpret_cast<void*>(&dt_down_val)},
    {138, reinterpret_cast<void*>(&dt_hp_recover)},    {139, reinterpret_cast<void*>(&dt_keep_frames)},
    {144, reinterpret_cast<void*>(&check_devil_trigger)},
    {102, reinterpret_cast<void*>(&set_action_upper)},
    {106, reinterpret_cast<void*>(&battle_footwork)}, {108, reinterpret_cast<void*>(&check_atck_etc)},
    {110, reinterpret_cast<void*>(&check_atck_sub)},
    {140, reinterpret_cast<void*>(&long_weapon_change)}, {142, reinterpret_cast<void*>(&double_jump_begin)},
    {109, reinterpret_cast<void*>(&init_jump_begin_slot)}, {146, reinterpret_cast<void*>(&move_player_before)},
    {147, reinterpret_cast<void*>(&before_action)},   {150, reinterpret_cast<void*>(&jump_begin)},
    {153, reinterpret_cast<void*>(&move_action_lower)},
    {160, reinterpret_cast<void*>(&taunt)},           {164, reinterpret_cast<void*>(&flipped)}, {165, reinterpret_cast<void*>(&flipped_air)},
    {166, reinterpret_cast<void*>(&flip)},
};

extern const int kSlotCount = (int)(sizeof kSlots / sizeof kSlots[0]);
