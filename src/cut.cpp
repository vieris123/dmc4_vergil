// cut.cpp: Judgement Cut (V3 M4, V4.4): cDSlashCtrl, the cut actions and their shells.
#include "vergil.hpp"


void ds_reset(VergilFields* f) {
    f->ds_update = f->ds_set_action = f->ds_just_release = f->ds_just_reserve = 0;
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
    const uint32_t m = motion_word(pl);
    if (m == 0x114 || m == 0x115 || m == 0x117 || m == 0x118) return true;
    for (const SeWindow& w : kCutChain)
        if (w.motion == m && w.bit == 0x18) return frame(pl) < w.to;
    return false;
}
bool is_trick_action(uint32_t a) {
    return a == (uint32_t)trick::kActAirTrick || a == (uint32_t)trick::kActTrickUp || a == (uint32_t)trick::kActTrickSide ||
           a == (uint32_t)trick::kActDownGround || a == (uint32_t)trick::kActDownAir ||
           a == (uint32_t)trick::kActTrickForward;
}
bool is_cut_id(uint32_t id) { return id == ds::kIdCut || id == ds::kIdCutJr || id == ds::kIdAirCut || id == ds::kIdAirCutJr; }

// cDSlashCtrl::update 0x4ED6F0, once a tick
void ds_update(void* pl, VergilFields* f) {
    // the cut is the Yamato's (SE cDSlashCtrl runs for it only): with Force Edge or Beowulf held, holding melee is their
    // charge (Round Trip, Drive, Beowulf's), not a Judgement Cut. A switch already reset it (place_weapons)
    if (held_weapon(pl) != wp::kYamato) {
        ds_reset(f);
        return;
    }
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
    down(f->ds_fx_wait);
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
        if (f->ds_tame_time <= 0.0f) f->ds_fx_wait = ds::kEffectTame;   // a new charge: the glow waits 5 frames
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
    else if (!cut || held_long) f->ds_just_reserve = 1;   // the reserve too needs the chain's hold (mashing chained)
    else f->ds_tame_time = 0.0f;
}

// uPlVergilShell_DSlash::calcPos 0x511370: the cut lands on the lock-on target, else on the enemies he hit last (SE: when
// the cut came from a run or an attack), each only within DSlash_MaxDistance (2000 cm) of him, at its centre; with none
// of them 5 m ahead
void* first_last_hit(VergilFields* f, void* pl, float out[3], bool limit) {
    float c[3];
    for (void* u : f->last_hit) {
        if (!alive_enemy(u)) continue;
        api->game->center(u, c);
        if (within(pl, c, limit)) { if (out) std::memcpy(out, c, 12); return u; }
    }
    return nullptr;
}
// the cut's phase 0 (SE): after footwork (mActionNoOld 1), or after an attack with no held lock-on, the enemy hit last
// (no distance test); else the lock-on / soft target, the ground cut only within DSlash_MaxDistance_LockOn 2000
void* cut_target(void* pl, VergilFields* f, uint32_t id) {
    const int old = at<int>(pl, 0x14F4);   // mActionNoOld
    f->cut_old_action = (uint8_t)old;
    void* u = nullptr;
    if (old == 1 || (old == 12 && !lock_target(pl, 0, 0))) u = first_last_hit(f, pl, nullptr, false);
    if (!u) {
        const uintptr_t t = lock_target(pl, 1, 1);
        if (t && (id != ds::kIdCut || lock_length(t) <= ds::kMaxDistance)) u = lock_unit(t);
    }
    return u;
}
// where a cut's shell lands (calcPos at each shell's setup): the cut's target's centre (alive, not the held lock-on,
// within 2000); else the held lock-on's point within 2000; else after footwork / an attack the last enemy hit within
// 2000; else the soft target's point within 2000; else 5 m ahead, 1.5 m up (SE calcPos 0x511370, which also uses the
// lock-on point +0x10). Returns the enemy the spot is on (null for the spot ahead).
void* cut_place(void* pl, VergilFields* f, float out[3]) {
    const uintptr_t locked = lock_target(pl, 0, 0);
    float c[3];
    if (alive_enemy(f->ds_target) && lock_unit(locked) != f->ds_target) {
        api->game->center(f->ds_target, c);
        if (within(pl, c)) { std::memcpy(out, c, 12); return f->ds_target; }
    }
    if (locked) {
        if (lock_length(locked) <= ds::kMaxDistance) {
            std::memcpy(out, reinterpret_cast<const float*>(locked + 0x10), 12);
            return lock_unit(locked);
        }
    } else if ((f->cut_old_action == 1 || f->cut_old_action == 12)) {
        if (void* u = first_last_hit(f, pl, out, true)) return u;
        if (const uintptr_t t = lock_target(pl, 1, 0)) {
            if (within(pl, reinterpret_cast<const float*>(t + 0x10))) {
                std::memcpy(out, reinterpret_cast<const float*>(t + 0x10), 12);
                return lock_unit(t);
            }
        }
    } else if (const uintptr_t t = lock_target(pl, 1, 0)) {
        if (within(pl, reinterpret_cast<const float*>(t + 0x10))) {
            std::memcpy(out, reinterpret_cast<const float*>(t + 0x10), 12);
            return lock_unit(t);
        }
    }
    const float* p = &at<float>(pl, pf::kPos);
    const float yaw = at<float>(pl, pf::kRotNow);
    out[0] = p[0] + std::sin(yaw) * ds::kOffsetZ;
    out[1] = p[1] + ds::kOffsetY;
    out[2] = p[2] + std::cos(yaw) * ds::kOffsetZ;
    return nullptr;
}

// the cut's hits: uPlVergilShell_DSlash (create 0x511300, update 0x511040) at the target (or ahead of him), static,
// hitting at DSlash_BeginColFrame 10 then every DSlash_LoopColFrame 5, DSlash_LoopColCount + 1 = 3 times: Collision\\pl030Shl
// group lv (spheres of 100 / 250 / 420 cm) with entry lv, the last with lv + 3 (the finisher). lv = his Concentration
// level (V6: 0 until then). Each shell is placed with SE's +-15 cm jitter on his x / y axes (uPlShl::getStartRndPos).
// The effect at the first hit (SE DSlash_BeginEffSeFrame 10): ec130_06v1-3 in a random direction, with its sound (style
// bank, where the shell is; SE uPlVergilShell_DSlash::update 0x511040 when mEffSeFrame runs out): a just cut's (or level 2's)
// first shell 0xEB, its others none; every shell of a plain cut 0xEC.
int g_cut_cls = -1;
constexpr int kSoundCutStrong = 0xEB, kSoundCut = 0xEC;

void cut_shell_update(dmc4_shell s, void* fp, float dt) {
    auto* c = static_cast<CutFields*>(fp);
    c->age += dt;
    // ours (the user, 2026-12-05: the cuts were "a bit too late to update enemy's position"): until its first hit the
    // shell follows the enemy it landed on, at the same place relative to its centre; SE fixes it at setup, 10 frames
    // before the hit, so a moving enemy was cut where it had been
    if (c->hits == 0 && c->unit) {
        if (alive_enemy(c->unit)) {
            float cc[3];
            api->game->center(c->unit, cc);
            const float pos[3] = {cc[0] + c->ofs[0], cc[1] + c->ofs[1], cc[2] + c->ofs[2]};
            api->shells->set_pos(s, pos);
        } else {
            c->unit = nullptr;
        }
    }
    const int total = ds::kLoopColCount + 1;
    if (c->hits < total && c->age >= ds::kBeginCol + ds::kLoopCol * c->hits) {
        const bool last = c->hits == total - 1;
        api->shells->set_collision(s, c->lv, last ? c->lv + 3 : c->lv, ds::kLoopCol, 1);
        if (c->hits == 0) {   // setEffectStayDir(list 0x39, lv + 2: ec130_06v1-3) in a random direction
            uint32_t seed = (uint32_t)(uintptr_t)fp ^ (uint32_t)api->frame_count() ^ 0x9E3779B9u;
            const float a = rnd_unit(seed) * 6.2831853f, b = (rnd_unit(seed) - 0.5f) * 3.1415927f;
            const float q[4] = {std::sin(b * 0.5f) * std::cos(a * 0.5f), std::sin(a * 0.5f), 0.0f, std::cos(b * 0.5f) * std::cos(a * 0.5f)};
            api->shells->set_rot(s, q);
            if (g_jdc_effect == 1) {   // DanteJdc's
                float pos[3];
                api->shells->get_pos(s, pos);
                api->game->effect_stay(2, 0x8E, q, pos, api->shells->owner(s), 0);
            } else {
                shell_fx(s, c->lv + 2, false);
            }
            const bool strong = c->just || c->lv >= 2;
            float shell_pos[3];
            void* owner = api->shells->owner(s);
            if (owner && (!strong || c->index == 0) && api->shells->get_pos(s, shell_pos))
                play_sound(owner, kBankStyle, strong ? kSoundCutStrong : kSoundCut, nullptr, -1, shell_pos);
        }
        ++c->hits;
    }
    if (c->hits >= total && c->age >= ds::kBeginCol + ds::kLoopCol * total) api->shells->end(s);
}

// just: a just-release cut (its level up DSlash_JustLvUp is 0 in his file; it picks the shell's sound)
void cut_spawn(void* pl, VergilFields* f, bool just) {
    if (g_cut_cls < 0) return;
    float pos[3];
    void* unit = cut_place(pl, f, pos);
    // getStartRndPos: +-15 cm along his x and y axes
    uint32_t seed = (uint32_t)api->frame_count() * 2654435761u ^ (f->cut_count + 1) * 40503u ^ f->serial;
    if (!seed) seed = 1;
    const float jx = (rnd_unit(seed) * 2.0f - 1.0f) * 15.0f, jy = (rnd_unit(seed) * 2.0f - 1.0f) * 15.0f;
    const float yaw = at<float>(pl, pf::kRotNow);
    pos[0] += jx * std::cos(yaw);
    pos[1] += jy;
    pos[2] -= jx * std::sin(yaw);
    const dmc4_shell s = api->shells->spawn(g_cut_cls, pl, pos, yaw);
    if (auto* c = static_cast<CutFields*>(api->shells->fields(s))) {
        c->lv = 0;
        c->just = just ? 1 : 0;
        c->index = (uint8_t)f->cut_count;   // cut_tick counts the shells after each spawn
        c->unit = alive_enemy(unit) ? unit : nullptr;
        if (c->unit) {
            float cc[3];
            api->game->center(c->unit, cc);
            for (int k = 0; k < 3; ++k) c->ofs[k] = pos[k] - cc[k];
        }
    }
}
void cut_hits_update(void*, VergilFields*) {}   // the shells keep their own clocks

// moveAtck_Yamato_Air_D_Slash_Fall: drift along the jump direction; from free2 on (0x119 frame 2) SE's fall gravity,
// ours ds::kAirEndGravity; setActionLand when he touches the ground falling
void cut_air_fall(void* pl, VergilFields* f, float fr, float prev) {
    api->players->calc_speed_xz(pl, at<float>(pl, pf::kJumpAng));
    if (!f->ds_free2 && se_window(motion_word(pl), 0x14, fr, prev < fr ? prev : -0.001f)) {
        f->ds_free2 = 1;
        at<float>(pl, pf::kAccY) = ds::kAirEndGravity;
    }
    if (at<float>(pl, pf::kVelY) <= 0.0f && api->players->is_land(pl)) api->players->set_action_land(pl);
}

// the cut (ids 14 / 17 / 20 / 23, add_move ticks; SE moveAtck_Yamato_D_Slash_0 / _0_JR / Air_D_Slash_0 / _0_JR)
void cut_tick(void* pl, uint32_t id) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    const bool air = id == ds::kIdAirCut || id == ds::kIdAirCutJr, just = id == ds::kIdCutJr || id == ds::kIdAirCutJr;
    const float fr = frame(pl);
    const float prev = f->cut_prev_frame;
    f->cut_prev_frame = fr;
    if (phase) se_speed(pl, f);   // 0x114 2x then 5x, 0x117 0.19x, 0x126 3.5x, 0x127 2.85x (then 1.0)
    if (!air) snap(pl);
    switch (phase) {
    case 0: {
        const int motion = just ? (air ? ds::kMotAirJr : ds::kMotJr) : (air ? ds::kMotAirStart : ds::kMotStart);
        if (air) set_jump_stat(pl, false);   // airborne (an air cut out of Trick Down's landing starts on the floor)
        api->players->set_motion(pl, motion, 0, 3.0f, 0.0f, just ? 2.0f : 1.0f);   // SE's speed events then rule
        if (id != ds::kIdCutJr) api->players->request_motion_attr(pl, 0, 4);
        if (id == ds::kIdAirCutJr) api->players->request_motion_attr(pl, 0, 1);   // no root translation
        f->ds_target = cut_target(pl, f, id);
        // SE turns toward the target 24 degrees a tick (the just cut at once); with no target and the stick pushed,
        // toward the stick (17 at once, 20 / 23 at 24 degrees; 14 doesn't); after a Rapid Slash (SE ids 28 / 29, ours
        // also its MoveDef hand-offs 0x82-0x85) with no lock-on or soft target he turns round
        if (f->ds_target) {
            api->game->center(f->ds_target, f->ds_target_pos);
            rotate_request(pl, api->players->target_angle(pl, f->ds_target_pos), id == ds::kIdCutJr ? 3.14159265f : trick::kTurnLockOn);
        } else if (id != ds::kIdCut && at<uint8_t>(pl, pf::kStickDir)) {
            const float a = at<float>(pl, pf::kStickYaw);
            if (id == ds::kIdCutJr) face(pl, a);
            else rotate_request(pl, a, trick::kTurnLockOn);
        }
        const uint32_t old = at<uint32_t>(pl, pf2::kAtckIdOld);
        const bool rapid = old == 28 || old == 29 || (old >= 0x82 && old <= 0x85);
        if (!air && rapid && !lock_target(pl, 1, 1)) face(pl, back_yaw(pl));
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
bool cut_begin(void* pl, VergilFields* f) {
    if (!f || !f->ds_set_action) return false;
    // SE: the stand bit. Ours (the user, 2026-12-05: "drops too fast when cancelling trick down with jdc, he doesn't
    // have the bounce there"): a cut charged during the aerial Trick Down's wind-up or 120 cm-a-frame drop is released
    // after he has touched down, nearly always; it stays the air cut, with its rise, through the Trick Down's landing
    const bool from_drop = f->down_air_jdc && at<int>(pl, pf::kAction) == trick::kActDownAir;
    f->down_air_jdc = 0;
    // ...and it counts as landed for the air attack count (SE's landing zeroes it): each air cut adds 5 (the attack +
    // DSlash1_Count) and the rise is 6 - 0.3 x (count - 1), so a Trick Down -> JDC loop lost its bounce and then fell
    // faster each round (the user, 2026-12-06: "jdc cancelling trick down falls too fast")
    if (from_drop) at<uint8_t>(pl, ds::kJumpAtckCnt) = 0;
    const bool land = (at<uint32_t>(pl, pf2::kActStat) & 1) != 0 && !from_drop;
    const uint32_t id = f->ds_just_release ? (land ? ds::kIdCutJr : ds::kIdAirCutJr) : (land ? ds::kIdCut : ds::kIdAirCut);
    ds_post_set_action_atck(f);   // clears the request (SE: setActionAtck's postSetActionAtck)
    f->ds_tame_window = 0.0f;     // the chain: no 25-frame wait (ds_update can't see a cut chained into the same id)
    api->players->set_action_atck(pl, id);
    return true;
}
