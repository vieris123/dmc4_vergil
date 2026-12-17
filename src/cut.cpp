// cut.cpp: Judgement Cut (V3 M4, V4.4): cDSlashCtrl, the cut actions and their shells.
#include "vergil.hpp"

namespace {
// seed_for salts
constexpr uint32_t kSaltCutJitter = 0x4A445300u, kSaltCutFx = 0x4A445400u;
// a turn of half a circle or more: at once
constexpr float kTurnAtOnce = 3.14159265f;
// frames between two shells of one cut while its free0 is on
constexpr float kSpawnInterval = 3.0f;
// getStartRndPos: the shells' jitter along his x and y axes (cm)
constexpr float kJitter = 15.0f;
}

void ds_reset(VergilFields* f) {
    f->ds_update = f->ds_set_action = f->ds_just_release = f->ds_just_reserve = 0;
    f->ds_cut_wait = 0;
    f->ds_enable_seq = 0;
    f->ds_just_right = 1;
    f->ds_just_time = f->ds_tame_time = f->ds_tame_window = 0.0f;
    f->ds_interval = 0.0f;   // SE cDSlashCtrl::reset / postSetActionAtck: mTameJustInterval = 0
    f->ds_fx_wait = 0.0f;
}
void ds_post_set_action_atck(VergilFields* f) {   // cDSlashCtrl::postSetActionAtck
    ds_reset(f);
    f->ds_enable_seq = 1;
    f->ds_tame_window = ds::kTameSeqBegin;
}

// a cut can still chain: before its end motion, or on the end motion before its just window has ended (melee there
// charges the next cut; afterwards combo A may cancel the cut as SE's windows allow: the user's pick, 2026-12-04)
bool chain_possible(void* pl) {
    const uint32_t motion = motion_word(pl);
    if (motion == ds::kMotStart || motion == ds::kMotCut || motion == ds::kMotAirStart || motion == ds::kMotAirCut) return true;
    for (const SeWindow& window : kCutChain)
        if (window.motion == motion && window.bit == 0x18) return frame(pl) < window.to;
    return false;
}
bool is_trick_action(uint32_t a) {
    return a == (uint32_t)trick::kActAirTrick || a == (uint32_t)trick::kActTrickUp || a == (uint32_t)trick::kActTrickSide ||
           a == (uint32_t)trick::kActDownGround || a == (uint32_t)trick::kActDownAir ||
           a == (uint32_t)trick::kActTrickForward;
}
bool is_cut_id(uint32_t id) { return id == ds::kIdCut || id == ds::kIdCutJr || id == ds::kIdAirCut || id == ds::kIdAirCutJr; }

// ---- cDSlashCtrl::update 0x4ED6F0, once a tick (ds_update and its steps) ----
namespace {
// melee this tick, as the charge reads it
struct MeleeState {
    bool held;
    bool released;    // this tick's release flag, or held last tick and not now
    bool held_long;   // the current hold, or the one a release ends, reached kChainHold ticks
    int ended_hold;   // ticks of the hold a release ends (0 without a release)
};

// ours (the user, 2026-12-14: the Flying Swallow's window was "too lenient, just a tap is enough to make it go off, and
// rising star has no room to trigger"): out of it a cut wants melee held kSwoopCutHold ticks before the release; a tap
// there is its Rising Star's (wallrun.cpp)
constexpr int kSwoopCutHold = 15;
// ours (the user, 2026-12-17: "can't release immediately off of enemy step"; SE lets a weapon-switch charge out through
// a jump / enemy step): the cut starts from checkBeforeAction (slot 147), which the game runs only with the action's
// cancel gate open, and the release request lasted one tick. In an enemy step's or a jump's first frames the gate is
// shut, so the release was lost; out of attacks it now waits up to kCutWaitTicks for the gate
constexpr uint8_t kCutWaitTicks = 30;
// ours (the user, 2026-12-17: "should check for held (not hold start) melee during non-attack actions if yamato's
// held"): in his jumps, falls and enemy steps a held melee charges and releases whatever motion plays. The windows
// came only from SE's events on the motion, and a jump / step out of another weapon's move plays that weapon's
// motions, which have none, so a weapon-switch charge never counted there (SE lets it out through them)
bool airborne_move(uint32_t action) {
    return action == (uint32_t)kActJump || action == (uint32_t)kActJumpAir || action == (uint32_t)kActFall ||
           action == (uint32_t)kActSideJump || action == (uint32_t)kActEnemyStep || action == (uint32_t)kActBwJump ||
           action == (uint32_t)kActBwJumpAir;
}
bool swoop_key(uint32_t motion) {
    return motion == kJdcKeyDive || motion == kJdcKeySlash || motion == kJdcKeyFall;
}
// the same hold out of a trick's start and arrival (0x500 / 0x501 / 0x502: the air trick, the Grim Trick, the side and
// forward tricks; not Trick Down's 0x504-0x506). The user, 2026-12-15: tapping attack right after a trick gave a cut
// instead of the attack, so reversals failed; the tap is now the attack's, buffered by 0x500 (tools/make_chartbl.py)
bool trick_key(uint32_t motion) {
    return motion == (uint32_t)trick::kAirStart || motion == (uint32_t)trick::kAirLand || motion == (uint32_t)trick::kAirAir;
}

// the action / attack / motion changes since last tick (SE postSetActionAtck / postSetMotion), whatever weapon he holds:
// a switch back to the Yamato then sees no stale change. Returns whether he is in a cut
bool ds_track_changes(VergilFields* f, uint32_t motion, uint32_t action, uint32_t atck_id) {
    // ours: the chain (kCutChain). A cut starts with melee released (the release fired it), so its charge begins with a
    // new press: no 25-frame wait, and the ticks without melee don't reset it
    const bool cut = action == (uint32_t)kActAttack && is_cut_id(atck_id);
    if (action == (uint32_t)kActAttack && (f->ds_action != (uint32_t)kActAttack || atck_id != f->ds_atck_id)) {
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
        } else if (!(action == (uint32_t)kActFall && f->ds_trick)) {
            f->ds_trick = 0;
        }
    }
    if (motion != f->ds_motion) {   // postSetMotion: the just-release buffer before the motion's just frame
        f->ds_reserve_end = se_begin(motion, 0x18);
        f->ds_reserve_srt = f->ds_reserve_end - ds::kJustReserve;
        if (f->ds_reserve_srt < 0.0f) f->ds_reserve_srt = f->ds_reserve_end = 9999.0f;
        f->ds_prev_frame = 0.0f;
    }
    f->ds_motion = motion;
    f->ds_atck_id = atck_id;
    f->ds_action = action;
    return cut;
}

// the release: this tick's release flag, or held last tick and not now (slot 153 doesn't run in a hit stop, and the
// release flag lasts one tick: a release made during the cut's own hit stop was lost)
MeleeState ds_read_melee(void* pl, VergilFields* f) {
    MeleeState melee;
    melee.held = melee_held(pl);
    melee.released = (at<uint32_t>(pl, pf::kBtnRel) & kBtnMelee) || (f->ds_held && !melee.held);
    f->ds_held = melee.held;
    const int hold_before = f->ds_hold;   // the hold a release ends
    f->ds_hold = melee.held ? (uint8_t)(f->ds_hold < 255 ? f->ds_hold + 1 : 255) : 0;
    melee.held_long = (melee.held ? f->ds_hold : hold_before) >= ds::kChainHold;
    melee.ended_hold = melee.released ? hold_before : 0;
    return melee;
}

// the just frame over every frame played since last tick (since frame 0 if the frame went back): the just cuts play at
// 3.5x / 2.85x, which stepped over their one-frame window
bool ds_just_crossed(VergilFields* f, uint32_t motion, float now) {
    const float since = f->ds_prev_frame < now ? f->ds_prev_frame : 0.0f;
    f->ds_prev_frame = now;
    return se_window_since(motion, 0x18, now, since) != nullptr;
}

// the charge and its release (the rest of cDSlashCtrl::update)
void ds_charge(void* pl, VergilFields* f, uint32_t motion, uint32_t action, bool cut, const MeleeState& melee, bool just) {
    const float now = frame(pl), rate = delta(pl);
    const bool keep = cut || f->ds_trick;   // a cut / a trick starts with melee up: ticks without it keep the charge
    const bool airborne = airborne_move(action);
    const bool normal = airborne || se_window(motion, 0x19, now) != nullptr;
    const bool charge = airborne || se_window(motion, 0x1A, now) != nullptr;
    const bool in_reserve = now >= f->ds_reserve_srt && f->ds_reserve_end >= now;
    f->ds_update = charge || normal || just || in_reserve;
    auto count_down = [rate](float& timer) { timer = timer - rate < 0.0f ? 0.0f : timer - rate; };
    count_down(f->ds_tame_window);
    count_down(f->ds_just_time);
    count_down(f->ds_interval);
    count_down(f->ds_fx_wait);
    if (f->ds_just_reserve && just) {   // the buffered early release, at the just frame
        f->ds_tame_time = 0.0f;
        f->ds_set_action = f->ds_just_release = 1;
        f->ds_just_reserve = f->ds_enable_seq = 0;
    }
    if (f->ds_set_action && f->ds_cut_wait) {   // a release still waiting for checkBeforeAction (cut_begin clears it)
        if (--f->ds_cut_wait == 0) ds_reset(f);
        return;
    }
    if (!f->ds_update) {
        if (!f->ds_enable_seq) ds_reset(f);
        return;
    }
    if (melee.held) {
        int just_window = se_work(motion, 0x18);
        if (!just_window) just_window = (int)ds::kJustFrame;
        if (f->ds_tame_time <= 0.0f) f->ds_fx_wait = ds::kEffectTame;   // a new charge: the glow waits 5 frames
        // ours (the user, 2026-12-17: "add a full charge for held charge without known start time during yamato
        // frames"): a hold begun under Force Edge / Beowulf is charged in full once the Yamato is in hand
        if (f->ds_foreign_hold && f->ds_tame_time < ds::kTameLoop) f->ds_tame_time = ds::kTameLoop;
        f->ds_tame_time += rate;
        if (!f->ds_enable_seq) {
            if (!f->ds_just_right || f->ds_tame_time < ds::kTameLoop || f->ds_interval > 0.0f) return;
            f->ds_just_time = (float)just_window;
            f->ds_just_right = 0;
            f->ds_interval = ds::kJustInterval;
            return;
        }
        if (just) {
            if (cut && !melee.held_long) {   // a press too short (mashing): no chain from this cut
                f->ds_enable_seq = 0;
                f->ds_tame_time = 0.0f;
                return;
            }
            f->ds_enable_seq = 0;
            f->ds_tame_time = ds::kTameLoop;
            f->ds_just_time = (float)just_window;
            f->ds_just_right = 0;
            f->ds_interval = ds::kJustInterval;
            return;
        }
        if (action != (uint32_t)kActAttack && !f->ds_trick) f->ds_enable_seq = 0;
        return;
    }
    if (f->ds_tame_window > 0.0f || f->ds_just_reserve) return;
    if (!melee.released) {
        if (!keep) ds_reset(f);
        return;
    }
    if ((swoop_key(motion) || trick_key(motion)) && melee.ended_hold < kSwoopCutHold) {   // a tap: no cut, the chance stays for a real hold
        f->ds_tame_time = 0.0f;
        f->ds_just_time = 0.0f;
        f->ds_enable_seq = 1;   // (a short hold over the just frame had used it up)
        return;
    }
    bool set = false, just_release = false;
    if (f->ds_enable_seq) {
        // in a cut the chain needs melee held at its just frame (the branch above): a release with the sequence still
        // on is a press made after it, which mashing turned into endless cuts (2026-12-04); only the just frame itself
        if ((just && (!cut || melee.held_long)) || (normal && !cut)) {
            set = true;
            just_release = just;
        }
    } else if (f->ds_tame_time >= ds::kTameLoop) {
        set = normal || just;
    }
    if (f->ds_just_time > 0.0f) just_release = true;
    f->ds_set_action = set;
    f->ds_just_release = just_release;
    f->ds_cut_wait = set && action != (uint32_t)kActAttack ? kCutWaitTicks : 0;   // an attack's own windows decide there
    if (set || now < f->ds_reserve_srt || f->ds_reserve_end < now) {
        if (set || !keep) f->ds_enable_seq = 0;   // a cut's / trick's early tap leaves the chance open for the next press
        f->ds_tame_time = 0.0f;
    }
    else if (!cut || melee.held_long) f->ds_just_reserve = 1;   // the reserve too needs the chain's hold (mashing chained)
    else f->ds_tame_time = 0.0f;
}
}

void ds_update(void* pl, VergilFields* f) {
    // the Flying Swallow's windows by its phase (wallrun.cpp), the DMC5 moves' by attack id (dmc5.cpp)
    uint32_t motion = wall_run_jdc_key(pl);
    if (!motion) motion = dmc5_motion_key(pl);
    const uint32_t action = at<uint32_t>(pl, pf::kAction), atck_id = at<uint32_t>(pl, pf::kAtckId);
    const bool cut = ds_track_changes(f, motion, action, atck_id);
    const MeleeState melee = ds_read_melee(pl, f);
    const bool just = ds_just_crossed(f, motion, frame(pl));
    // the cut is the Yamato's (SE cDSlashCtrl runs for it only): with Force Edge or Beowulf held, holding melee is their
    // charge (Round Trip, Drive, Beowulf's), not a Judgement Cut. A switch already reset it (place_weapons); the
    // bookkeeping above stays current, so a switch back sees no stale release or motion change
    if (held_weapon(pl) != wp::kYamato) {
        f->ds_foreign_hold = melee.held;   // a hold that outlasts the switch has no Yamato start time
        ds_reset(f);
        return;
    }
    if (!melee.held) f->ds_foreign_hold = 0;
    ds_charge(pl, f, motion, action, cut, melee, just);
}

// uPlVergilShell_DSlash::calcPos 0x511370: the cut lands on the lock-on target, else on the enemies he hit last (SE: when
// the cut came from a run or an attack), each only within DSlash_MaxDistance (2000 cm) of him, at its centre; with none
// of them 5 m ahead
void* first_last_hit(VergilFields* f, void* pl, float out[3], bool limit) {
    float center[3];
    for (void* unit : f->last_hit) {
        if (!alive_enemy(unit)) continue;
        api->game->center(unit, center);
        if (within(pl, center, limit)) {
            if (out) std::memcpy(out, center, sizeof center);
            return unit;
        }
    }
    return nullptr;
}
// the cut's phase 0 (SE): after footwork (mActionNoOld 1), or after an attack with no held lock-on, the enemy hit last
// (no distance test); else the lock-on / soft target, the ground cut only within DSlash_MaxDistance_LockOn 2000
void* cut_target(void* pl, VergilFields* f, uint32_t id) {
    const int old_action = at<int>(pl, pf::kActionOld);
    f->cut_old_action = (uint8_t)old_action;
    void* target = nullptr;
    if (old_action == kActFootwork || (old_action == kActAttack && !lock_pick(pl, false, false)))
        target = first_last_hit(f, pl, nullptr, false);
    if (!target) {
        const LockPick lock = lock_pick(pl, true, true);
        if (lock && (id != ds::kIdCut || lock.distance <= ds::kMaxDistance)) target = lock.unit;
    }
    return target;
}
// where a cut's shell lands (calcPos at each shell's setup): the cut's target's centre (alive, not the held lock-on,
// within 2000); else the held lock-on's point within 2000; else after footwork / an attack the last enemy hit within
// 2000; else the soft target's point within 2000; else 5 m ahead, 1.5 m up (SE calcPos 0x511370, which also uses the
// lock-on point +0x10). Returns the enemy the spot is on (null for the spot ahead).
void* cut_place(void* pl, VergilFields* f, float out[3]) {
    const LockPick locked = lock_pick(pl, false, false);
    if (alive_enemy(f->ds_target) && locked.unit != f->ds_target) {
        float center[3];
        api->game->center(f->ds_target, center);
        if (within(pl, center)) {
            std::memcpy(out, center, sizeof center);
            return f->ds_target;
        }
    }
    if (locked) {
        if (locked.distance <= ds::kMaxDistance) {
            std::memcpy(out, locked.point, sizeof locked.point);
            return locked.unit;
        }
    } else {
        if (f->cut_old_action == kActFootwork || f->cut_old_action == kActAttack)
            if (void* unit = first_last_hit(f, pl, out, true)) return unit;
        if (const LockPick soft = lock_pick(pl, true, false)) {
            if (within(pl, soft.point)) {
                std::memcpy(out, soft.point, sizeof soft.point);
                return soft.unit;
            }
        }
    }
    const float ahead[3] = {0.0f, ds::kOffsetY, ds::kOffsetZ};
    offset_by_yaw(unit_pos(pl), at<float>(pl, pf::kRotNow), ahead, out);
    return nullptr;
}

// the cut's hits: uPlVergilShell_DSlash (create 0x511300, update 0x511040) at the target (or ahead of him), static,
// hitting at DSlash_BeginColFrame 10 then every DSlash_LoopColFrame 5, DSlash_LoopColCount + 1 = 3 times: Collision\\pl030Shl
// group lv (spheres of 100 / 250 / 420 cm) with entry lv, the last with lv + 3 (the finisher). lv = SE's Concentration
// level: always 0 here (Lv1, 100 cm; Concentration is dropped). Each shell is placed with SE's +-15 cm jitter on his x /
// y axes (uPlShl::getStartRndPos).
// The effect at the first hit (SE DSlash_BeginEffSeFrame 10): ec130_06v1-3 in a random direction, with its sound (style
// bank, where the shell is; SE uPlVergilShell_DSlash::update 0x511040 when mEffSeFrame runs out): a just cut's (or level 2's)
// first shell 0xEB, its others none; every shell of a plain cut 0xEC.
int g_cut_cls = -1;
constexpr int kSoundCutStrong = 0xEB, kSoundCut = 0xEC;

void cut_shell_update(dmc4_shell s, void* fp, float dt) {
    auto* cut = static_cast<CutFields*>(fp);
    cut->age += dt;
    // ours (the user, 2026-12-05: the cuts were "a bit too late to update enemy's position"): until its first hit the
    // shell follows the enemy it landed on, at the same place relative to its centre; SE fixes it at setup, 10 frames
    // before the hit, so a moving enemy was cut where it had been
    if (cut->hits == 0 && cut->unit) {
        if (alive_enemy(cut->unit)) {
            float center[3];
            api->game->center(cut->unit, center);
            const float position[3] = {center[0] + cut->ofs[0], center[1] + cut->ofs[1], center[2] + cut->ofs[2]};
            api->shells->set_pos(s, position);
        } else {
            cut->unit = nullptr;
        }
    }
    const int total = ds::kLoopColCount + 1;
    if (cut->hits < total && cut->age >= ds::kBeginCol + ds::kLoopCol * cut->hits) {
        const bool last = cut->hits == total - 1;
        api->shells->set_collision(s, cut->lv, last ? cut->lv + 3 : cut->lv, ds::kLoopCol, 1);
        if (cut->hits == 0) {   // setEffectStayDir(list 0x39, lv + 2: ec130_06v1-3) in a random direction
            void* owner = api->shells->owner(s);
            uint32_t seed = seed_for(owner, kSaltCutFx + cut->index);
            const float yaw = rnd_unit(seed) * 6.2831853f, pitch = (rnd_unit(seed) - 0.5f) * 3.1415927f;
            const float quat[4] = {std::sin(pitch * 0.5f) * std::cos(yaw * 0.5f), std::sin(yaw * 0.5f), 0.0f,
                                   std::cos(pitch * 0.5f) * std::cos(yaw * 0.5f)};
            api->shells->set_rot(s, quat);
            if (g_jdc_effect == 1) {   // DanteJdc's
                float shell_pos[3];
                api->shells->get_pos(s, shell_pos);
                api->game->effect_stay(2, 0x8E, quat, shell_pos, owner, 0);
            } else {
                shell_fx(s, cut->lv + 2, false);
            }
            const bool strong = cut->just || cut->lv >= 2;
            float shell_pos[3];
            if (owner && (!strong || cut->index == 0) && api->shells->get_pos(s, shell_pos))
                play_sound(owner, kBankStyle, strong ? kSoundCutStrong : kSoundCut, nullptr, -1, shell_pos);
        }
        ++cut->hits;
    }
    if (cut->hits >= total && cut->age >= ds::kBeginCol + ds::kLoopCol * total) api->shells->end(s);
}

// just: a just-release cut (its level up DSlash_JustLvUp is 0 in his file; it picks the shell's sound)
void cut_spawn(void* pl, VergilFields* f, bool just) {
    if (g_cut_cls < 0) return;
    float position[3];
    void* unit = cut_place(pl, f, position);
    // getStartRndPos: +-15 cm along his x and y axes
    uint32_t seed = seed_for(pl, kSaltCutJitter + f->cut_count);
    const float jitter[3] = {(rnd_unit(seed) * 2.0f - 1.0f) * kJitter, (rnd_unit(seed) * 2.0f - 1.0f) * kJitter, 0.0f};
    const float yaw = at<float>(pl, pf::kRotNow);
    offset_by_yaw(position, yaw, jitter, position);
    const dmc4_shell shell = api->shells->spawn(g_cut_cls, pl, position, yaw);
    if (auto* cut = static_cast<CutFields*>(api->shells->fields(shell))) {
        cut->lv = 0;
        cut->just = just ? 1 : 0;
        cut->index = (uint8_t)f->cut_count;   // cut_tick counts the shells after each spawn
        cut->unit = alive_enemy(unit) ? unit : nullptr;
        if (cut->unit) {
            float center[3];
            api->game->center(cut->unit, center);
            for (int axis = 0; axis < 3; ++axis) cut->ofs[axis] = position[axis] - center[axis];
        }
    }
}

// moveAtck_Yamato_Air_D_Slash_Fall: drift along the jump direction; from free2 on (0x119 frame 2) SE's fall gravity,
// ours ds::kAirEndGravity; setActionLand when he touches the ground falling
static void air_cut_fall(void* pl, VergilFields* f) {
    api->players->calc_speed_xz(pl, at<float>(pl, pf::kJumpAng));
    if (!f->ds_free2 && window_crossed(pl, f, kSeFree2)) {
        f->ds_free2 = 1;
        acc_y(pl) = ds::kAirEndGravity;
    }
    if (landed(pl)) api->players->set_action_land(pl);
}

// the cut (ids 14 / 17 / 20 / 23, add_move ticks; SE moveAtck_Yamato_D_Slash_0 / _0_JR / Air_D_Slash_0 / _0_JR)
void cut_tick(void* pl, uint32_t id) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    const bool air = id == ds::kIdAirCut || id == ds::kIdAirCutJr, just = id == ds::kIdCutJr || id == ds::kIdAirCutJr;
    begin_tick(pl, f);
    if (phase) se_speed(pl, f);   // 0x114 2x then 5x, 0x117 0.19x, 0x126 3.5x, 0x127 2.85x (then 1.0)
    if (!air) snap(pl);
    switch (phase) {
    case 0: {
        const int motion = just ? (air ? ds::kMotAirJr : ds::kMotJr) : (air ? ds::kMotAirStart : ds::kMotStart);
        if (air) set_jump_stat(pl, false);   // airborne (an air cut out of Trick Down's landing starts on the floor)
        play(pl, motion, 0, 3.0f, 0.0f, just ? 2.0f : 1.0f);   // SE's speed events then rule
        if (id != ds::kIdCutJr) api->players->request_motion_attr(pl, 0, 4);
        if (id == ds::kIdAirCutJr) api->players->request_motion_attr(pl, 0, 1);   // no root translation
        f->ds_target = cut_target(pl, f, id);
        // SE turns toward the target 24 degrees a tick (the just cut at once); with no target and the stick pushed,
        // toward the stick (17 at once, 20 / 23 at 24 degrees; 14 doesn't); after a Rapid Slash (SE ids 28 / 29, ours
        // also its MoveDef hand-offs 0x82-0x85) with no lock-on or soft target he turns round
        if (f->ds_target) {
            float target_center[3];
            api->game->center(f->ds_target, target_center);
            rotate_request(pl, api->players->target_angle(pl, target_center), id == ds::kIdCutJr ? kTurnAtOnce : trick::kTurnLockOn);
        } else if (id != ds::kIdCut && at<uint8_t>(pl, pf::kStickDir)) {
            const float stick_yaw = at<float>(pl, pf::kStickYaw);
            if (id == ds::kIdCutJr) face(pl, stick_yaw);
            else rotate_request(pl, stick_yaw, trick::kTurnLockOn);
        }
        if (!air && cb::is_rapid_slash(at<uint32_t>(pl, pf::kAtckIdOld)) && !lock_pick(pl, true, true)) face(pl, back_yaw(pl));
        f->ds_free2 = 0;
        if (air) {   // SE: clearSpd, the rise (+ AirComboLoop_AddSpeedY per air attack), setInertiaMove, addJumpAtckCnt
            clear_speed(pl);
            uint8_t& count = at<uint8_t>(pl, pf::kJumpAtckCnt);   // setActionAtck already counted this attack
            // ours (the user, 2026-12-14: "jdc gravity can be a bit inconsistent"): the just cut rises and falls as the
            // plain one (SE's DSlashJR rise 4.0 / gravity -0.1 floated it differently); the air-count decay stays SE's
            vel_y(pl) = ds::kAirSpeedY + (float)(count - 1) * ds::kAirComboAddSpeedY;
            acc_y(pl) = ds::kAirGravity;
            api->players->set_inertia_move(pl);   // keeps x 0.2 (first air attack) / x 0.9 of his speed, clamped
            const int add = ds::kCut1Count;   // SE's just cut adds DSlash1_Count too (0x4DD5E4 reads it)
            count = (uint8_t)(count + add > 50 ? 50 : count + add);
        }
        f->cut_timer = 0.0f;
        f->cut_count = 0;
        restart_windows(f);
        open_cancels(pl);   // SE: mIsCancelCehckEnable = 1 (the windows are the motions' SE ones)
        phase = just ? 10 : 1;
        break;
    }
    case 1:
        if (air) air_cut_fall(pl, f);
        if (!motion_end(pl)) break;
        play(pl, air ? ds::kMotAirCut : ds::kMotCut, 0, 3.0f);
        restart_windows(f);
        phase = 10;
        break;
    case 10:
        if (air) air_cut_fall(pl, f);
        f->cut_timer -= delta(pl);
        if (window_crossed(pl, f, kSeFree0) && f->cut_timer <= 0.0f) {
            cut_spawn(pl, f, just);
            ++f->cut_count;
            f->cut_timer = kSpawnInterval;
        }
        if (!motion_end(pl)) break;
        play(pl, air ? ds::kMotAirEnd : ds::kMotEnd, 0, 3.0f);
        phase = 11;
        break;
    case 11:
        if (air) air_cut_fall(pl, f);
        if (!motion_end(pl) || !in_action(pl, kActAttack)) break;   // landed: the land action took over
        if (air) fall_after_move(pl, vel_y(pl));
        else api->players->set_action_footwork(pl, 10.0f, 1);
        break;
    }
    end_tick(pl, f);
}

// SE checkBeforeAction_DSlash: a released charge starts the cut (just release: 17 / 23)
bool cut_begin(void* pl, VergilFields* f) {
    if (!f || !f->ds_set_action) return false;
    // SE: the stand bit. Ours (the user, 2026-12-05: "drops too fast when cancelling trick down with jdc, he doesn't
    // have the bounce there"): a cut charged during the aerial Trick Down's wind-up or 120 cm-a-frame drop is released
    // after he has touched down, nearly always; it stays the air cut, with its rise, through the Trick Down's landing
    const bool from_drop = f->down_air_jdc && in_action(pl, trick::kActDownAir);
    f->down_air_jdc = 0;
    // ...and it counts as landed for the air attack count (SE's landing zeroes it): each air cut adds 5 (the attack +
    // DSlash1_Count) and the rise is 6 - 0.3 x (count - 1), so a Trick Down -> JDC loop lost its bounce and then fell
    // faster each round (the user, 2026-12-06: "jdc cancelling trick down falls too fast")
    if (from_drop) at<uint8_t>(pl, pf::kJumpAtckCnt) = 0;
    const bool land = (at<uint32_t>(pl, pf::kActStat) & 1) != 0 && !from_drop;
    const uint32_t id = f->ds_just_release ? (land ? ds::kIdCutJr : ds::kIdAirCutJr) : (land ? ds::kIdCut : ds::kIdAirCut);
    ds_post_set_action_atck(f);   // clears the request (SE: setActionAtck's postSetActionAtck)
    f->ds_tame_window = 0.0f;     // the chain: no 25-frame wait (ds_update can't see a cut chained into the same id)
    api->players->set_action_atck(pl, id);
    return true;
}
