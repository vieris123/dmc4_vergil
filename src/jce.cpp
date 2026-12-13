// jce.cpp: Judgement Cut End (attack 31; SE uPlayerVergil::moveAtck_Yamato_D_Slash_Zetsu 0x4DD6B0, its shells
// uPlVergilShell_Zetto 0x519010-0x519750 and uPlVergilShell_ZettoDamage 0x5197C0-0x51A0C0, SE IDB).
//
// SE: the Yamato's row 0 (command 81 = style held + melee, ground, the C_COMMAND window, etc 18 = max Concentration), or
// its same-time push from the A combo (melee and style within 2 frames, drive.cpp). Ours, for testing (the user,
// 2026-12-06: "make judgement cut end available in human form too for testing, we'll balance it later"): no etc
// condition, so no DT / Concentration. The DT end of the move (Zetto_EndDevilFrame, reqVergil) isn't ported.
//
// The move (phases as SE's):
//   0  motion 0x121 (bank 1 block 0x21), attribute 4, the ground snap, the lock-on turn, effect 0x1A on him
//   1  free0: Zetto_CreateShellFrame (10) ticks later the main shell; free2: effect 0x58 (normal costume) on him;
//      the motion's end: Zetto_WaitFrame (82) ticks of waiting, the enemies held Zetto_EnemyFixFrame (60) ticks on
//   2  waiting, with the afterimages (setZanzouEffect 0x4DC340, called every waiting tick: its two triples wait for
//      0x121's frame 96 / 89, which the ended motion is past, so both go on the first tick; see afterimages); then
//      motion 0x122
//   3  past frame Zetto_CreateFinishShellFrame (108) of 0x122: every damage shell's impact, the first at once, the rest
//      Zetto_FinishColFrame0-1 (5-25) ticks apart at random
//   4  free2: effect 0x59; the motion's end: he turns round (cRotateCtrl::getInverse) and goes to footwork
// The main shell (uPlVergilShell_Zetto): at him, his turn, 60 ticks, Collision\pl030Shl group 4 (a 13.5 m sphere 12 m
// ahead, 2 m behind) with .atk entry 7 (no damage: it only finds them), through; one slash effect 0x1E placed at random in
// Zetto_EffectBoxRange (10 m x 5 m) around it. Each enemy it touches gets a damage shell (uPlVergilShell_ZettoDamage) at
// the hit, following the enemy's centre: after BeginColFrame0-1 (20-30) ticks effect 0x42 on it and LoopColCount (4) hits
// of group 5 (a 5 cm sphere) entry 8 (135) every LoopColFrame (5); at the hold, entry 11 (the hold) for 30; at its
// impact, entry 12 (1100) for 30 and effect 0x20 on the enemy, then it ends. Leaving the move before its impact ends
// them (jce_show).
// SE's setShellCollision(atk entry, col group, ...) puts the entry first; the hook's set_collision takes the group first.
// Left out: the hold's freeze (SE's ATKX slow rate has no DX9 reader), effect 0x42 ending at the impact (it fades with its
// shell 30 ticks later), the DT / costume variants of the effects. Its sounds are the motions' (rMotionSe) and slots.cpp's
// action_change_sounds (SE setActionUpperBdy's key-off and voice stop).
#include "vergil.hpp"

namespace {

constexpr uint32_t kMotionStart = 0x121, kMotionFinish = 0x122;
// rPlayerParamVergil::mYamato (chartbl\pl030param; Vibed/RE/pl030param_fields.json)
constexpr float kWaitFrame = 82.0f, kCreateShellFrame = 10.0f, kEnemyFixFrame = 60.0f, kFinishFrame = 108.0f;
constexpr float kBeginCol0 = 20.0f, kBeginCol1 = 30.0f, kLoopColFrame = 5.0f, kFinishCol0 = 5.0f, kFinishCol1 = 25.0f;
constexpr int kLoopColCount = 4;
constexpr float kBoxRange[3] = {1000.0f, 0.0f, 500.0f};
constexpr float kShellLife = 60.0f;
// setZanzouEffect's frames of 0x121 and its distances (cm)
constexpr float kAfterimageFrameFirst = 96.0f, kAfterimageFrameSecond = 89.0f;
// its effects' variant (getEffectGroupFlag: 1 << (charge x 10 + Concentration + 3 x DT), bit 31 = the normal costume):
// SE needs max Concentration for the move (etc 18), so its effects play that variant (Concentration 2); with the base
// one (bit 0) most of the afterimage lines were off (the user, 2026-12-06: "no after images")
constexpr uint32_t kGroup = 0x80000004u;
// Collision\pl030Shl groups / pl030Shl.atk entries
constexpr int kGroupArea = 4, kGroupEnemy = 5, kAtkFind = 7, kAtkSlash = 8, kAtkHold = 11, kAtkImpact = 12;
// the hold's and the impact's collision time (ticks)
constexpr float kHoldTime = 30.0f, kImpactTime = 30.0f;
// jce_flags bits
constexpr uint8_t kFlagFree0 = 1, kFlagAreaMade = 2, kFlagHeld = 4, kFlagFree2Fx = 8, kFlagAfterimage1 = 0x10,
                  kFlagAfterimage2 = 0x20;
// seed_for salts (one per random draw site)
constexpr uint32_t kSaltImpact = 0x4A43E101u, kSaltBegin = 0x4A43E200u, kSaltSlashFx = 0x4A43E301u;
// list 0x39 effects
constexpr int kFxHalo = 0x1A, kFxFree2 = 0x58, kFxFinishFree2 = 0x59, kFxSlash = 0x1E, kFxEnemySlash = 0x42,
              kFxEnemyImpact = 0x20;

// the row (SE row 0, etc 18 dropped for testing): attr, id, level, command kind, command, weapon, style, etc, as, cancel
const uint32_t kRow[14] = {2, kIdJce, 7, 1, 0x51, wp::kYamato, 0xFFFFFFFF, 0, 1, 0x03000001, 0, 0, 0, 0};

int g_area_cls = -1, g_dmg_cls = -1;

float random_range(uint32_t& seed, float low, float high) { return low + rnd_unit(seed) * (high - low); }

// ---- the per-enemy damage shell ----
enum DmgPhase : uint8_t { kWait = 1, kSlash, kHold, kImpactWait, kImpact };
struct DmgFields {
    void* target;
    float frame;
    float hit_pos[3];
    uint8_t phase;
    uint8_t col_count;
    uint8_t pad[2];
};

void dmg_impact_now(dmc4_shell shell, DmgFields* damage) {
    api->shells->set_collision(shell, kGroupEnemy, kAtkImpact, kImpactTime, 0);
    if (alive_enemy(damage->target)) unit_fx(damage->target, kFxEnemyImpact, kGroup);
    damage->frame = kImpactTime;
    damage->phase = kImpact;
}

void dmg_update(dmc4_shell shell, void* shell_fields, float dt) {
    auto* damage = static_cast<DmgFields*>(shell_fields);
    if (damage->target && alive_enemy(damage->target)) {   // SE: the target's centre (a breakable stays where it was hit)
        float center[3];
        api->game->center(damage->target, center);
        api->shells->set_pos(shell, center);
    } else {
        damage->target = nullptr;
        api->shells->set_pos(shell, damage->hit_pos);
    }
    switch (damage->phase) {
    case kWait:
        damage->frame -= dt;
        if (damage->frame <= 0.0f) {
            damage->col_count = kLoopColCount;
            damage->frame = 0.0f;
            shell_fx(shell, kFxEnemySlash, true, kGroup);
            damage->phase = kSlash;
        }
        break;
    case kSlash:
        if (damage->col_count > 0) {
            damage->frame -= dt;
            if (damage->frame <= 0.0f) {
                damage->frame = kLoopColFrame;
                --damage->col_count;
                api->shells->set_collision(shell, kGroupEnemy, kAtkSlash, kLoopColFrame, 0);
            }
        }
        break;
    case kImpactWait:
        damage->frame -= dt;
        if (damage->frame <= 0.0f) dmg_impact_now(shell, damage);
        break;
    case kImpact:
        damage->frame -= dt;
        if (damage->frame <= 0.0f) api->shells->end(shell);
        break;
    default:
        break;
    }
}

// impactShell_DlashZetsuFixDamage: every damage shell of his holds its enemy
void hold_all(void* player) {
    dmc4_shell shells[32];
    const int count = api->shells->list(g_dmg_cls, player, shells, 32);
    for (int index = 0; index < count; ++index) {
        auto* damage = static_cast<DmgFields*>(api->shells->fields(shells[index]));
        if (!damage) continue;
        api->shells->set_collision(shells[index], kGroupEnemy, kAtkHold, kHoldTime, 0);
        damage->phase = kHold;
    }
}
// impactShell_DlashZetsuImpactDamage: the first at once, each next one 5-25 ticks after the start at random
void impact_all(void* player) {
    dmc4_shell shells[32];
    const int count = api->shells->list(g_dmg_cls, player, shells, 32);
    uint32_t seed = seed_for(player, kSaltImpact);
    float wait = 0.0f;
    for (int index = 0; index < count; ++index) {
        auto* damage = static_cast<DmgFields*>(api->shells->fields(shells[index]));
        if (!damage) continue;
        if (wait > 0.0f) {
            damage->frame = wait;
            damage->phase = kImpactWait;
        } else {
            dmg_impact_now(shells[index], damage);
        }
        wait = random_range(seed, kFinishCol0, kFinishCol1);
    }
}

// ---- the main shell: finds the enemies ----
struct AreaFields {
    float age;
    uint8_t fx_done;
    uint8_t pad[3];
};

void area_update(dmc4_shell shell, void* shell_fields, float dt) {
    auto* area = static_cast<AreaFields*>(shell_fields);
    if (!area->fx_done) {   // SE: one 0x1E (Zetto_EffectFrame 1) at a random point of the box, turned with him
        area->fx_done = 1;
        void* player = api->shells->owner(shell);
        float shell_pos[3];
        api->shells->get_pos(shell, shell_pos);
        if (player) {
            uint32_t seed = seed_for(player, kSaltSlashFx);
            const float offset[3] = {(rnd_unit(seed) - 0.5f) * kBoxRange[0], (rnd_unit(seed) - 0.5f) * kBoxRange[1],
                                     (rnd_unit(seed) - 0.5f) * kBoxRange[2]};
            const float yaw = at<float>(player, pf::kRotNow);
            float position[3];
            offset_by_yaw(shell_pos, yaw, offset, position);
            const float quat[4] = {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
            player_fx_stay(player, kFxSlash, position, quat, -1, kGroup);
        }
    }
    area->age += dt;
    if (area->age > kShellLife) api->shells->end(shell);
}

void area_hit(dmc4_shell shell, void*, const dmc4_shell_hit* hit) {
    if (!hit || !hit->victim) return;
    void* player = api->shells->owner(shell);
    if (!player) return;
    dmc4_shell shells[32];   // one damage shell per enemy
    const int count = api->shells->list(g_dmg_cls, player, shells, 32);
    for (int index = 0; index < count; ++index) {
        const auto* damage = static_cast<DmgFields*>(api->shells->fields(shells[index]));
        if (damage && damage->target == hit->victim) return;
    }
    const dmc4_shell damage_shell = api->shells->spawn(g_dmg_cls, player, hit->pos, 0.0f);
    if (auto* damage = static_cast<DmgFields*>(api->shells->fields(damage_shell))) {
        damage->target = hit->victim;
        std::memcpy(damage->hit_pos, hit->pos, sizeof damage->hit_pos);
        // its own seed: the frame, him, and how many he has (several enemies are found on one tick)
        uint32_t seed = seed_for(player, kSaltBegin + (uint32_t)count);
        damage->frame = random_range(seed, kBeginCol0, kBeginCol1);
        damage->phase = kWait;
    }
}

void make_area(void* player) {
    const dmc4_shell shell = api->shells->spawn(g_area_cls, player, unit_pos(player), at<float>(player, pf::kRotNow));
    if (shell) api->shells->set_collision(shell, kGroupArea, kAtkFind, kShellLife, 1);
}

// setZanzouEffect (normal costume): the afterimages, turned with him. SE places them at joint 0's world position plus
// 200 / 300 / 400 cm along the world z axis (not along his facing; uEffect::setParam -> setQuatPos takes a world
// position), each turned by his mQuat: 0x63 and 0x67 at +200, 0x65 at +300, 0x64 and 0x66 at +400, 0x68 at the joint.
// Ours takes his centre and puts the distances ahead of him (kept: a placement change needs a look in the game)
void afterimages(void* player, VergilFields* fields) {
    const float motion_frame = frame(player);
    const bool first = !(fields->jce_flags & kFlagAfterimage1) && motion_frame >= kAfterimageFrameFirst;
    const bool second = !(fields->jce_flags & kFlagAfterimage2) && motion_frame >= kAfterimageFrameSecond;
    if (!first && !second) return;
    const float yaw = at<float>(player, pf::kRotNow);
    float hips[3];
    api->game->center(player, hips);
    const float quat[4] = {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
    auto ahead = [&](float distance, float* out) {
        const float offset[3] = {0.0f, 0.0f, distance};
        offset_by_yaw(hips, yaw, offset, out);
    };
    float at_200[3], at_300[3], at_400[3];
    ahead(200.0f, at_200);
    ahead(300.0f, at_300);
    ahead(400.0f, at_400);
    if (first) {
        fields->jce_flags |= kFlagAfterimage1;
        player_fx_stay(player, 0x63, at_200, quat, kFxJce, kGroup);
        player_fx_stay(player, 0x65, at_300, quat, kFxJce, kGroup);
        player_fx_stay(player, 0x67, at_200, quat, kFxJce, kGroup);
    }
    if (second) {
        fields->jce_flags |= kFlagAfterimage2;
        player_fx_stay(player, 0x64, at_400, quat, kFxJce, kGroup);
        player_fx_stay(player, 0x66, at_400, quat, kFxJce, kGroup);
        player_fx_stay(player, 0x68, hips, quat, kFxJce, kGroup);
    }
}

// the move was left before its impact: its main shell (it would find more enemies) and the damage shells not impacted
// yet go. SE kills every damage shell when an action change leaves attack 31 (notifyShell_DSlashZetsuKill 0x4F6BA0 from
// setActionUpperBdy), impacted ones too; ours keeps the impacts (the normal end's footwork comes while they play). Before
// this, shells left in their slash / hold stayed until the room changed, and a later JCE's area_hit skipped their enemies
void end_unimpacted_shells(void* player) {
    dmc4_shell shells[32];
    int count = g_area_cls >= 0 ? api->shells->list(g_area_cls, player, shells, 32) : 0;
    for (int index = 0; index < count; ++index) api->shells->end(shells[index]);
    count = g_dmg_cls >= 0 ? api->shells->list(g_dmg_cls, player, shells, 32) : 0;
    for (int index = 0; index < count; ++index) {
        const auto* damage = static_cast<DmgFields*>(api->shells->fields(shells[index]));
        if (damage && (damage->phase == kWait || damage->phase == kSlash || damage->phase == kHold))
            api->shells->end(shells[index]);
    }
}

} // namespace

// every action change (slots.cpp set_action_upper) ends the move: he is shown again (from JCE's side only: a put-away
// clone stays hidden) and the shells of a move left before its impact go
void jce_show(void* pl, VergilFields*) {
    set_hidden(pl, kHideJce, false);
    end_unimpacted_shells(pl);
}

void jce_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    switch (phase) {
    case 0:
        snap(pl);
        play(pl, kMotionStart, 4, 3.0f);   // SE: requestSetMotion + attribute 4
        clear_speed(pl);
        se_turn(pl);
        open_cancels(pl);
        f->jce_flags = 0;
        set_hidden(pl, kHideJce, false);
        f->jce_timer2 = 0.0f;
        f->timer0 = f->timer1 = 0.0f;
        // the ground halo: SE id 11, killEffectId(11) at free0 (ours kFxJceHalo); SE passes the ground's material
        // (getEfctMtrlFlg), which picks one of its surface variants (records 49 / 50, 63 / 64)
        player_fx_reg(pl, kFxHalo, kFxJceHalo, true, kGroup);
        ++phase;
        break;
    case 1:
        if (!(f->jce_flags & kFlagFree0) && window_crossed(pl, f, kSeFree0)) {
            f->timer1 = kCreateShellFrame;
            f->jce_flags |= kFlagFree0;
            // SE killEffectId(11) ends the ground halo (0x1A) at once; ours lets it fade (the user, 2026-12-06: it "ends too
            // abruptly")
            player_fx_end(pl, kFxJceHalo);
        }
        if (!(f->jce_flags & kFlagFree2Fx) && window_crossed(pl, f, kSeFree2)) {
            player_fx_reg(pl, kFxFree2, kFxJce, false, kGroup);
            f->jce_flags |= kFlagFree2Fx;
        }
        if (motion_end(pl)) {
            // ours: SE hides him by a means not found yet. At 0x121's end: its dash runs on frames 80-97 (the hips 3 m
            // forward, no root motion); his hurt / push slots go off at 78, and hiding him there cut the dash (the user,
            // 2026-12-06: "he disappears too early before the dash ends")
            set_hidden(pl, kHideJce, true);
            f->timer0 = kWaitFrame;
            f->jce_timer2 = kEnemyFixFrame;
            ++phase;
        }
        break;
    case 2:
        f->timer0 -= delta(pl);
        afterimages(pl, f);
        if (f->timer0 <= 0.0f) {
            play(pl, kMotionFinish, 4, 3.0f);
            set_hidden(pl, kHideJce, false);
            f->jce_flags &= ~kFlagFree2Fx;
            ++phase;
        }
        break;
    case 3:
        if (frame(pl) > kFinishFrame) {
            impact_all(pl);
            ++phase;
        }
        [[fallthrough]];
    case 4:
        if (!(f->jce_flags & kFlagFree2Fx) && window_crossed(pl, f, kSeFree2)) {
            player_fx_reg(pl, kFxFinishFree2, kFxJce, false, kGroup);
            f->jce_flags |= kFlagFree2Fx;
        }
        if (motion_end(pl)) {
            face(pl, back_yaw(pl));   // cRotateCtrl::getInverse
            api->players->set_action_footwork(pl, 0.0f, 1);
            end_tick(pl, f);
            return;
        }
        break;
    default:
        break;
    }
    // the main shell, Zetto_CreateShellFrame ticks after free0
    if ((f->jce_flags & kFlagFree0) && !(f->jce_flags & kFlagAreaMade)) {
        f->timer1 -= delta(pl);
        if (f->timer1 <= 0.0f) {
            make_area(pl);
            f->jce_flags |= kFlagAreaMade;
        }
    }
    // the hold, Zetto_EnemyFixFrame ticks after the first motion's end
    if (f->jce_timer2 > 0.0f) {
        f->jce_timer2 -= delta(pl);
        if (f->jce_timer2 <= 0.0f && !(f->jce_flags & kFlagHeld)) {
            f->jce_flags |= kFlagHeld;
            hold_all(pl);
        }
    }
    end_tick(pl, f);
}

void register_jce() {
    api->players->add_move_row(self, character, kRow);
    api->players->add_move(self, character, kIdJce, &jce_tick);
    dmc4_shell_class area = {};
    area.size = sizeof area;
    area.name = "DSlashZetsu";
    area.fields_size = sizeof(AreaFields);
    area.update = area_update;
    area.hit = area_hit;
    g_area_cls = api->shells->register_class(self, &area);
    dmc4_shell_class damage = {};
    damage.size = sizeof damage;
    damage.name = "DSlashZetsuDamage";
    damage.fields_size = sizeof(DmgFields);
    damage.update = dmg_update;
    g_dmg_cls = api->shells->register_class(self, &damage);
    if (g_area_cls < 0 || g_dmg_cls < 0) api->log(self, DMC4_LOG_ERROR, "Judgement Cut End's shell classes didn't register");
}
