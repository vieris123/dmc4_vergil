// slots.cpp: his vtable slots (DX9 Dante's numbering), his rows and actions.
#include "vergil.hpp"

// SE uPlayerVergil::poseMotionTblRockon (0x12439F8): the lock-on stance motions, 6 directions x 7 (his bank 2)
static const int kPoseRockon[6][7] = {
    {0x209, 0x209, 0x209, 0x209, 0x209, 0x209, 0x209}, {0x217, 0x217, 0x217, 0x217, 0x217, 0x217, 0x217},
    {0x228, 0x228, 0x228, 0x228, 0x228, 0x228, 0x228}, {0x210, 0x210, 0x210, 0x210, 0x210, 0x210, 0x210},
    {0x221, 0x221, 0x221, 0x221, 0x221, 0x221, 0x221}, {0x202, 0x202, 0x202, 0x202, 0x202, 0x202, 0x202},
};

// 106 getBattleFootworkMotionNo (SE 173): by the held weapon (weapons.cpp). DX9's setActionFootwork 0x7AA2C0 calls
// uPlayer's own (0xFFFF) directly, so nothing asks this slot yet; his idle / walk / stance follow the weapon through
// the class motion callback (weapons.cpp weapon_motion)
int __fastcall battle_footwork(void* pl, void*) { return battle_footwork_motion(pl); }

// 140 setupLongWeaponChange (SE 214): the base's, then his stance table and its +-70 degree limit
void __fastcall long_weapon_change(void* pl, void*) {
    using Fn = void(__fastcall*)(void*, void*);
    reinterpret_cast<Fn>(api->players->base_slot(character, 140))(pl, nullptr);
    at<const void*>(pl, 0x16DC) = kPoseRockon;
    at<float>(pl, 0x16E8) = -1.2217305f;
    at<float>(pl, 0x16EC) = 1.2217305f;
}

// 142 checkWJumpBegin (SE 216 is uPlayer's 0x803880): the double jump (JUMP_MODE_NORM_W_LO), allowed up to the action
// table's wJumpCnt. SE Vergil has no double jump; ours runs Dante's table (one), so wherever an air move opened C_JUMP (SE opens it
// for the enemy step: Starfall's dive 21-25, the air combos) a jump press gave Dante's double jump (the user, 2026-12-06:
// "normal jump cancels starfall ... that shouldn't happen"). Refused: no double jump, as SE. The enemy step
// (checkEmJumpBegin) is tried before this slot and reads no window; the wall jump (checkWallJumpBegin) is its own check.
bool __fastcall wall_jump_begin(void*, void*) {
    return false;
}

// 150 checkJumpBegin: Dante's (the jump, the lock-on jumps), without its Gilgamesh jump. With Gilgamesh held (+0x1DC0
// mWeaponCtrl's held sword = 5, from Dante's loadout his class still carries) and checkHaveGmJump, Dante's 0x7B8570 makes
// the jump setAction(42), his GilgameshRollingBegin; 42 is Vergil's Trick Down air, so a jump played it ("neutral jump
// does an instant Trick Down", 2026-12-04, back whenever Gilgamesh was the held weapon). The held sword is moved off 5
// for the call (only that branch reads it there). uPlayer's slot 150 is a stub (returns 0): the jump is per class.
bool __fastcall jump_begin(void* pl, void*) {
    int32_t& held = at<int32_t>(pl, 0x1DC0);
    const int32_t keep = held;
    if (held == 5) held = -1;
    using Fn = bool(__fastcall*)(void*, void*);
    const bool r = reinterpret_cast<Fn>(api->players->base_slot(character, 150))(pl, nullptr);
    held = keep;
    if (r) bw_jump_redirect(pl);   // with Beowulf the neutral / forward / back jump is his flip (SE checkJumpBegin)
    return r;
}

// 147 checkBeforeAction (SE 224): a released Judgement Cut first (SE checkBeforeAction_DSlash), then uPlayer's (dash,
// holy action, weapon change), without Dante's style actions
// ours (the user, 2026-12-05: Over Drive "more likely to trick up"; then "letting you lock on"): with Force Edge on the
// ground, a trick press (Trick Up, or with lock-on the air trick / Trick Side / Down / Forward) waits up to kOdBuffer
// ticks for melee: Over Drive is style held + melee (command 81), and the trick took the style press on its own tick. Melee in time: Over Drive's row takes it; else the style press comes again for
// Trick Up (0xFF lets it through)
// Off (0): it broke SE's lock-off Drive spam tech (the user, 2026-12-05: "tech doesn't work with grace period"); SE's
// same-frame rule stands until the tech's inputs are known. 5 was the tried value.
constexpr uint8_t kOdBuffer = 0;
bool od_possible(void* pl, const VergilFields* f) {
    return held_weapon(pl) == wp::kForceEdge && api->players->is_land(pl) && !f->rt_out &&
           at<uint32_t>(pl, pf::kAtckId) != 0x4C;
}
void od_buffer(void* pl, VergilFields* f) {
    if (f->tu_delay == 0xFF) f->tu_delay = 0;   // last tick's replay wasn't taken
    if (!f->tu_delay) return;
    if (at<uint32_t>(pl, pf::kBtnTrg) & 1) {    // melee: Over Drive's row (style still held) gets it this tick
        f->tu_delay = 0;
        return;
    }
    if (++f->tu_delay > kOdBuffer) {
        f->tu_delay = 0xFF;
        at<uint32_t>(pl, pf::kBtnTrg) |= 0x200;
    }
}

bool __fastcall before_action(void* pl, void*) {
    if (VergilFields* f = fields_of(pl)) od_buffer(pl, f);
    weapon_change(pl);   // before the base's checkWeaponChange (SE's rules, the backward button)
    if (VergilFields* f = fields_of(pl)) ss_check_shot(pl, f);
    if (cut_begin(pl, fields_of(pl))) return true;
    using Fn = bool(__fastcall*)(void*, void*);
    return reinterpret_cast<Fn>(api->players->player_slot(147))(pl, nullptr);
}

// 160 setProvokeMtn (SE 240): his taunts by style rank (bank 0 blocks 150-153, 158, 166)
void __fastcall taunt(void* pl, void*) {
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
void flip_step(void* pl, int motion, float footwork_interp) {
    int& phase = at<int>(pl, 0x1504);
    if (phase == 0) {
        clear_speed(pl);
        api->players->set_motion(pl, motion, 4, 3.0f, 0.0f, 1.0f);
        ++phase;
    } else if (phase == 1 && at<uint8_t>(pl, 0x2A54) == 1) {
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
// DX9 uPlayer: mJump.data +0x16B4 (36-byte entries [mode][5 types], control at +32), type +0x16B8, mode +0x16BC; stick
// power +0x141C, move angle +0x1E24 (uPlayer::adjustJumpSpeed 0x7ACCE0)
constexpr uintptr_t kJumpData = 0x16B4, kJumpType = 0x16B8, kJumpMode = 0x16BC, kStickPower = 0x141C,
                    kMoveAngle = 0x1E24;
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
        at<int>(pl, kJumpType) = kJumpTypeBack;
        at<int>(pl, kJumpMode) = 0;
        at<float>(pl, pf::kVelY) = kSpeedY;
        at<float>(pl, pf::kAccY) = kAddY;
        at<float>(pl, pf::kMoveVel) = kSpeedXZ;
        at<float>(pl, pf::kMoveAcc) = kAddXZ;
        api->players->calc_speed_xz(pl, back_angle);
        ++phase;
        return;
    }
    if (phase != 1) return;
    if (at<float>(pl, pf::kVelY) <= 0.0f && api->players->is_land(pl)) {
        api->players->set_action_land(pl);
        return;
    }
    if (at<uint32_t>(pl, kStickPower) != 0) {
        const uint8_t* table = at<const uint8_t*>(pl, kJumpData);
        const int type = at<int>(pl, kJumpType), mode = at<int>(pl, kJumpMode);
        const float control = table && type >= 0 && type < 5 && mode >= 0
                                  ? *reinterpret_cast<const float*>(table + 36 * (type + 5 * mode) + 32)
                                  : kControlFallback;
        const float move_angle = at<float>(pl, kMoveAngle), step = control * delta(pl);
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
constexpr int kActionAttack = 12;
constexpr uint32_t kForceEdgeFirst = 53, kForceEdgeLast = 76, kRapidDt = 29, kRapidDtDash = 0x84, kRapidDtEnd = 0x85;
constexpr int kRapidDtEndMotion = 0x12A;
constexpr uint8_t kNotInRapid = 2;
}

void rapid_melee_update(void* pl, VergilFields* f) {
    const uint32_t id = at<uint32_t>(pl, pf::kAtckId);
    const bool in_rapid = at<int>(pl, pf::kAction) == col_bit::kActionAttack &&
                          (id == col_bit::kRapidDt || id == col_bit::kRapidDtDash || id == col_bit::kRapidDtEnd);
    const bool melee = (at<uint32_t>(pl, pf::kBtnOn) & 1) != 0;
    if (!in_rapid) {
        f->rapid_melee = col_bit::kNotInRapid;
    } else if (f->rapid_melee == col_bit::kNotInRapid) {
        f->rapid_melee = melee ? 1 : 0;
    } else if (!melee) {
        f->rapid_melee = 0;
    }
}

int hit_slot_allowed(void* pl, int slot) {
    if (at<int>(pl, pf::kAction) != col_bit::kActionAttack) return slot != 3;
    const uint32_t id = at<uint32_t>(pl, pf::kAtckId);
    if (id >= col_bit::kForceEdgeFirst && id <= col_bit::kForceEdgeLast) {
        if (slot >= 3 && slot <= 5) return 0;   // Concentration below level 2
        return 1;                               // 6-8: level 2
    }
    if ((id == col_bit::kRapidDt || id == col_bit::kRapidDtDash) && (int)motion_word(pl) != col_bit::kRapidDtEndMotion &&
        (slot == 0 || slot == 1 || slot == 8)) {
        VergilFields* f = fields_of(pl);
        if (!f) return 1;
        // the move started this tick (its first motion's slots rise before the plugin's next tick): melee now
        if (f->rapid_melee == col_bit::kNotInRapid) return (at<uint32_t>(pl, pf::kBtnOn) & 1) != 0;
        return f->rapid_melee;
    }
    return 1;
}

void __fastcall move_player_before(void* pl, void*) {
    using Fn = void(__fastcall*)(void*, void*);
    reinterpret_cast<Fn>(api->players->base_slot(character, 146))(pl, nullptr);
    weapon_change_gate_off(pl);   // switching on every tick; the running attack stays drawn with its weapon (weapons.cpp)
    if (VergilFields* f = fields_of(pl)) {
        rapid_melee_update(pl, f);
        ds_update(pl, f);
        ds_charge_fx_update(pl, f);
        cut_hits_update(pl, f);
        ss_update(pl, f);
        turn_grace_update(pl, f);
        bw_damage_update(pl, f);
        bw_uv_update(pl, f);
        motion_effects_update(pl, f);
        round_trip_update(pl, f);
        // a melee hold during Over Drive / Drive (75 / 76) blocks Round Trip until melee is let go (check_atck_sub)
        // cleared after the release tick: command 30 fires on the release itself (mBtnRel +0x1414)
        if (!(at<uint32_t>(pl, pf::kBtnOn) & 1) && !(at<uint32_t>(pl, 0x1414) & 1)) f->rt_drive_hold = 0;
        else if (at<int>(pl, pf::kAction) == 12 && (at<uint32_t>(pl, pf::kAtckId) == 75 || at<uint32_t>(pl, pf::kAtckId) == 76))
            f->rt_drive_hold = 1;
        same_time_push(pl, f);
        fe_charge_fx_update(pl, f);
        trick_lag_update(pl, f);
        dt_update(pl, f);
        doppel_update(pl, f);
    }
    if (at<uint32_t>(pl, pf::kAtckId) == cb::kIdCombo) at<uint8_t>(pl, 0x20C8) = 1;   // Combo B: mIsFlipCancel
    if (VergilFields* f = fields_of(pl)) place_weapons(pl, f);
}

// 109 initJumpBegin (SE uPlayerVergil 0x4E5440): the base's, then an enemy step (type 4) gives Trick Up back, and every
// new jump resets the pose state (mPose.stat +0x16D0)
void __fastcall init_jump_begin_slot(void* pl, void*, int type) {
    using Fn = void(__fastcall*)(void*, void*, int);
    reinterpret_cast<Fn>(api->players->base_slot(character, 109))(pl, nullptr, type);
    if (VergilFields* f = fields_of(pl)) {
        if (type == 4) f->trick_up_count = 0;
    }
    at<uint32_t>(pl, 0x16D0) = 0;
}

// 153 moveActionLower: his trick actions; the rest is the base's (uPlayer's 0-34 inside it, Dante's 35-57)
bool __fastcall move_action_lower(void* pl, void*) {
    if (VergilFields* f = fields_of(pl)) {
        f->trick_wait = f->trick_wait > delta(pl) ? f->trick_wait - delta(pl) : 0.0f;
        // SE movePlayerBefore: landed (mCollMgr->mLand) and not in Trick Up itself (a ground Trick Up waits on the floor
        // for its free0). Ours keeps the ground Trick Up's count at 0 there anyway: a ground Trick Up and an air one in
        // the same air time (kept, the user's emergent-gameplay rule)
        if (api->players->is_land(pl)) f->trick_up_count = 0;
    }
    switch (at<int>(pl, pf::kAction)) {
    case trick::kActAirTrick: air_trick(pl); return true;
    case trick::kActTrickUp: trick_up(pl); return true;
    case trick::kActTrickSide: trick_side(pl); return true;
    case trick::kActTrickForward: trick_forward(pl); return true;
    case trick::kActDownGround: trick_down(pl, true); return true;
    case trick::kActDownAir: trick_down(pl, false); return true;
    case 32: case 33: case 34: dt_action(pl, at<int>(pl, pf::kAction)); return true;   // DT on / off (devil.cpp)
    case 44: bw_jump_begin(pl); return true;   // the Beowulf jump (beowulf.cpp)
    case 45: bw_jump_air(pl); return true;
    }
    using Fn = bool(__fastcall*)(void*, void*);
    return reinterpret_cast<Fn>(api->players->base_slot(character, 153))(pl, nullptr);
}

// 110 checkAtckSub (SE 177): uPlayer's for the attack rows (attr 0-2); his trick rows (attr 4: lock-on held, 6: not)
// start their actions, as SE's (and Dante's style rows) do
constexpr uint32_t kIdRoundTripRow = 63, kIdRoundTripAirRow = 64;   // roundtrip.cpp's rows
bool __fastcall check_atck_sub(void* pl, void*, uint32_t* row, uint32_t yoyaku_arg) {
    using Fn = bool(__fastcall*)(void*, void*, uint32_t*, uint32_t);
    // the flag is a char: checkAtck 0x803B70 sets only the low byte of its stack word (and in footwork, mActLimit 0x400,
    // not even that), so the rest is stack garbage. Read whole, unlocked Trick Up was always the buffering pass and
    // never started (the user, 2026-12-07: "no unlocked trick up"; the garbage changed with V6)
    const uint32_t yoyaku = yoyaku_arg & 0xFF;
    // ours (the chain): in a cut a melee press charges the next cut, so the melee rows (combo A) don't take it. SE's
    // cut ends buffer C_NORM0 from frame 0 and open it on the just frame: the press that should charge reserved combo A,
    // which then replaced the cut exactly when the chain's window came
    if (row[0] == 0 && at<int>(pl, pf::kAction) == 12 && is_cut_id(at<uint32_t>(pl, pf::kAtckId)) && chain_possible(pl)) return false;
    // ours: a melee hold that ran through Over Drive / Drive is Drive's charge, not Round Trip's (command 30 = melee held
    // 105 ticks and let go: a level 1+ Drive's release, or an early press held through Over Drive, threw the sword; the
    // user, 2026-12-12: "round trip now supersedes drive follow up")
    if ((row[1] == kIdRoundTripRow || row[1] == kIdRoundTripAirRow) && fields_of(pl) && fields_of(pl)->rt_drive_hold)
        return false;
    if (reinterpret_cast<Fn>(api->players->player_slot(110))(pl, nullptr, row, yoyaku)) return true;
    const uint32_t attr = row[0];
    if (attr == 9) {   // SE rows 'N'-'Q': a formation's command (form_inputs) and its etc check reserve it
        VergilFields* f = fields_of(pl);
        if (!f || !f->cmd) return false;
        const uint8_t kind = row[1] == fm::kIdCircle ? fm::kCircle : row[1] == fm::kIdGale ? fm::kGale
                           : row[1] == fm::kIdAssault ? fm::kAssault : row[1] == fm::kIdRain ? fm::kRain : fm::kNone;
        if (kind && kind == f->cmd && form_allowed(pl, f, kind)) {
            f->form_reserve = kind;
            f->cmd = fm::kNone;
            f->ss_reserve = 0;   // the press that ended Rain's command isn't a single sword too
        }
        return false;
    }
    if (attr == 8) {   // SE row 'M': a gun press reserves a summoned sword (cSSwordCtrl::reserveShot); no action starts
        if (row[1] == ss::kIdSword && (at<uint32_t>(pl, pf::kBtnTrg) & 0x2))
            if (VergilFields* f = fields_of(pl)) f->ss_reserve = 1;
        return false;
    }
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
    // ours: with Force Edge on the ground every trick press waits for melee first (Over Drive; od_buffer), locked on too
    // (the user, 2026-12-05: SE's lock-off Drive spam tech, now with lock-on). The replayed press (0xFF) goes through;
    // od_buffer clears it on the next tick
    if (kOdBuffer && f->tu_delay != 0xFF && od_possible(pl, f)) {
        if (!f->tu_delay) f->tu_delay = 1;
        return false;
    }
    switch (row[1]) {
    case trick::kIdTrickDown:
        set_atck_id(pl, trick::kIdTrickDown);
        api->players->set_action(pl, api->players->is_land(pl) ? trick::kActDownGround : trick::kActDownAir);
        return true;
    case trick::kIdTrickSide: {
        const int side = stick_side(pl);
        if (!side) return false;   // not sideways: the next rows (the air trick)
        f->trick_right = side < 0;
        f->trick_side_air = !api->players->is_land(pl);
        set_atck_id(pl, trick::kIdTrickSide);
        api->players->set_action(pl, trick::kActTrickSide);
        if (f->trick_side_air) at<uint32_t>(pl, pf::kActLimit) &= ~1u;   // its action word snaps to the ground
        return true;
    }
    case trick::kIdAirTrick:
        if (trick_forward_ready(pl, f)) {   // ours: back then forward (swords.cpp) = Trick Forward
            trick_forward_used(f);
            f->trick_fwd_air = !api->players->is_land(pl);
            set_atck_id(pl, 0);
            api->players->set_action(pl, trick::kActTrickForward);
            if (f->trick_fwd_air) at<uint32_t>(pl, pf::kActLimit) &= ~1u;   // its action word snaps to the ground
            return true;
        }
        if (f->trick_wait > 0.0f || !api->players->lockon_target(pl, nullptr)) return false;
        set_atck_id(pl, trick::kIdAirTrick);
        api->players->set_action(pl, trick::kActAirTrick);
        return true;
    case trick::kIdTrickUpLock:
        // back then forward is Trick Forward (the air trick row, after this one): command 7 also sees the forward half
        // (the user, 2026-12-07: "back+forward trick tends to get eaten by trick up")
        if (trick_forward_ready(pl, f)) return false;
        [[fallthrough]];
    case trick::kIdTrickUp:
        if (f->trick_up_count > 0 || at<int>(pl, pf::kAction) == trick::kActAirTrick) return false;
        set_atck_id(pl, trick::kIdTrickUp);
        api->players->set_action(pl, trick::kActTrickUp);
        return true;
    }
    return false;
}

// 108 checkAtckEtcSub (SE 175): a row's etc condition. SE's base: 0 always, 1 in Devil Trigger (isDevilTrigger, DX9 slot
// 134). His own 2-19 need what isn't built yet (summoned swords V4, Force Edge's Round Trip V5, Concentration V6) and
// refuse, except 19 (the air trick: not while melee is pressed during an attack). Dante's 108 read etc 1 as one of his
// own conditions, so the DT Rapid Slash (row 29) played without DT (2026-12-04).
bool __fastcall check_atck_etc(void* pl, void*, int id) {
    switch (id) {
    case 0: return true;
    case 1: {
        using Fn = bool(__fastcall*)(void*, void*);
        return reinterpret_cast<Fn>((*reinterpret_cast<uintptr_t**>(pl))[134])(pl, nullptr);
    }
    case 19: return at<int>(pl, pf::kAction) != 12 || !(at<uint32_t>(pl, pf::kBtnTrg) & 1);
    // SE 12-18 (checkAtckEtcSub 0x4EC070): Force Edge's Round Trip out or not (rt_out), not in Over Drive
    // 0x4C / A combo 3 0x37, DT; 18's max Concentration is level 2 until V6 (the user's pick), so DT alone
    case 12: case 13: case 14: case 15: case 16: case 17: case 18: {
        const VergilFields* vf = fields_of(pl);
        const bool thrown = vf && vf->rt_out;   // Round Trip's sword is out (roundtrip.cpp)
        const uint32_t atck = at<uint32_t>(pl, pf::kAtckId);
        using Fn = bool(__fastcall*)(void*, void*);
        const bool dt = reinterpret_cast<Fn>((*reinterpret_cast<uintptr_t**>(pl))[134])(pl, nullptr);
        switch (id) {
        case 12: return thrown;
        case 13: return !thrown;
        case 14: return !thrown && atck != 0x4C;
        case 15: return !thrown && atck != 0x37;
        case 16: return !thrown && atck != 0x37 && dt;
        case 17: return !thrown && dt;
        default: return dt;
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

// his trick rows (kAtckDefTbl: attr, id, level, command kind, command, weapon, style, etc, as, cancel words x 5),
// added in this order: each goes to the front, so Trick Down (lock-on + back + style, command 8) is tried first, then
// Trick Side (lock-on + left / right + style: no command, check_atck_sub reads the stick), then the air trick (lock-on +
// style in any direction, no command, as SE's row: DX9's command 2 refused a forward stick). Windows as SE's: C_GUN;
// Trick Up C_JUMP (SE) or C_GUN (ours, the user 2026-12-05: "trick up can't cancel a lot of moves": many open the trick
// window but not the jump one, e.g. Starfall's dive): two cmdOr entries (bit 2), either open window is enough.
// his summoned sword's row (SE row 65 'M': attr 8, the gun press, the C_GUN window like the tricks)
extern const uint32_t kSwordRow[14] = {8, ss::kIdSword, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0};
// the formations' rows (SE rows 58 / 61-64: attr 9, their commands checked by form_inputs)
extern const uint32_t kFormRows[4][14] = {
    {9, fm::kIdCircle, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
    {9, fm::kIdGale, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
    {9, fm::kIdAssault, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
    {9, fm::kIdRain, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
};

// the fifth (ours, the user 2026-12-06: "put trick up on lockon-forward", as DMC5 Vergil): Trick Up on lock-on + forward +
// style too (DX9 command 7, Dante's Air Trick input), registered last so it's tried before the plain air trick
extern const uint32_t kTrickRows[5][14] = {
    {6, trick::kIdTrickUp, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 3, 3, 0x4000005, 0x6000005, 0, 0, 0},
    {4, trick::kIdAirTrick, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0x13, 3, 0x6000001, 0, 0, 0, 0},
    {4, trick::kIdTrickSide, 3, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
    {4, trick::kIdTrickDown, 3, 1, 8, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x6000001, 0, 0, 0, 0},
    {4, trick::kIdTrickUpLock, 3, 1, 7, 0xFFFFFFFF, 0xFFFFFFFF, 0, 3, 0x4000005, 0x6000005, 0, 0, 0},
};

// 37 hitMessage (his attack hit something; the base slot sets the hit flag): notes the enemy for the Judgement Cut's
// target (SE cLastAttackCtrl::add), then the base's. Called on the attacker with (its group, the struck group); the
// struck actor is that group's collision manager (+0x98) -> report actor (+0xD8), as uActor::damagePreMessage
// 0x4A7F30 reads them. Until 2026-12-05 this took the manager for the enemy, so last_hit never filled.
void __fastcall hit_message(void* pl, void*, void* group, void* other) {
    if (VergilFields* f = fields_of(pl)) {
        f->bw_hit = 1;   // Beowulf's moves (SE mIsHitMessage): Straight's dash stops, Lunar Phase's hit effect
        void* mgr = other ? *reinterpret_cast<void**>(static_cast<char*>(other) + 0x98) : nullptr;
        void* u = mgr ? *reinterpret_cast<void**>(static_cast<char*>(mgr) + 0xD8) : nullptr;
        combob_on_hit(pl, u);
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

// SE uPlayerVergil::setActionUpperBdy 0x4E6710's sounds: every new action stops these (style bank: Drive's charge loop
// 0x65, Beowulf's 0x79 / 0x7C / 0x7F / 0x82, and 0x398 / 0x394, whatever plays them); leaving an attack that is or was
// Judgement Cut End (31) plays style 0x1A0 (msse 450 zettou_KEY_OFF) where he is and core 0x2BB (msse 499 STP_VOICE, cuts
// his voice); leaving action 23 (the taunt: SE re-enables his weapons there) plays 0x2BB
constexpr int kStopOnNewAction[] = {0x398, 0x65, 0x394, 0x79, 0x7C, 0x7F, 0x82};
constexpr int kSoundJceKeyOff = 0x1A0, kSoundStopVoice = 0x2BB;
constexpr int kActionTaunt = 23;
void action_change_sounds(void* pl) {
    for (const int sound_id : kStopOnNewAction) stop_loop_sound(pl, kBankStyle, sound_id);
    const int old_action = at<int>(pl, 0x14F4);   // mActionNoOld: the base's setActionUpperBdy has just written it
    if (old_action == 12) {
        if (at<uint32_t>(pl, pf::kAtckId) == kIdJce || at<uint32_t>(pl, pf2::kAtckIdOld) == kIdJce) {
            play_sound(pl, kBankStyle, kSoundJceKeyOff, nullptr, -1, &at<float>(pl, pf::kPos));
            play_sound(pl, kBankCore, kSoundStopVoice);
        }
    } else if (old_action == kActionTaunt) {
        play_sound(pl, kBankCore, kSoundStopVoice);
    }
}

// 102 setActionUpperBdy (every action change; setActionAtck runs it too): the base's, then SE's mSetActionClearSpeed
// (uPlayerSE::setActionUpperBdy): after Trick Side / Trick Down the next action starts with no velocity and no move speed
void __fastcall set_action_upper(void* pl, void*, int action) {
    using Fn = void(__fastcall*)(void*, void*, int);
    reinterpret_cast<Fn>(api->players->base_slot(character, 102))(pl, nullptr, action);
    action_change_sounds(pl);
    at<uint8_t>(pl, 0x20C8) = 0;   // mIsFlipCancel: SE's setActionUpperBdy clears it (Combo B sets it again)
    // Beowulf's effect id 12 (Starfall's dive glow, Kick 13's, the charge glow) ends with the action, as SE's
    // setActionUpperBdy ends the charge: the registration alone (EFCT_TYPE_ERASE_RESET) left Starfall's glow on after a
    // jump cancel (the user, 2026-12-05). A move registers its own after this (its phase 0 runs later in the tick)
    player_fx_kill(pl, 12);
    player_fx_kill(pl, kJceFxId);   // Judgement Cut End's (SE EFCT_TYPE_ERASE_ACT_CHG)
    player_fx_kill(pl, kJceHaloId);  // and its ground halo (SE id 11, also ERASE_ACT_CHG): it stayed on after a trick
                                     // cancel (the user, 2026-12-06)
    VergilFields* f = fields_of(pl);
    if (f) f->dt_effect_fix = 0;   // SE setActionUpperBdy clears mDevilEffectFix
    if (f) jce_show(pl, f);   // Judgement Cut End hid him: any action change shows him again
    if (f && f->clear_on_action) {
        f->clear_on_action = 0;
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
    {140, reinterpret_cast<void*>(&long_weapon_change)}, {142, reinterpret_cast<void*>(&wall_jump_begin)},
    {109, reinterpret_cast<void*>(&init_jump_begin_slot)}, {146, reinterpret_cast<void*>(&move_player_before)},
    {147, reinterpret_cast<void*>(&before_action)},   {150, reinterpret_cast<void*>(&jump_begin)},
    {153, reinterpret_cast<void*>(&move_action_lower)},
    {160, reinterpret_cast<void*>(&taunt)},           {164, reinterpret_cast<void*>(&flipped)}, {165, reinterpret_cast<void*>(&flipped_air)},
    {166, reinterpret_cast<void*>(&flip)},
};


extern const int kSlotCount = (int)(sizeof kSlots / sizeof kSlots[0]);
