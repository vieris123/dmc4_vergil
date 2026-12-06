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
//   2  waiting, with the afterimages (setZanzouEffect: the normal costume's 0x63 / 0x65 / 0x67 at motion frame 96,
//      0x64 / 0x66 / 0x68 at 89, 200 / 300 / 400 cm ahead of his hips); then motion 0x122
//   3  past frame Zetto_CreateFinishShellFrame (108) of 0x122: every damage shell's impact, the first at once, the rest
//      Zetto_FinishColFrame0-1 (5-25) ticks apart at random
//   4  free2: effect 0x59; the motion's end: he turns round (cRotateCtrl::getInverse) and goes to footwork
// The main shell (uPlVergilShell_Zetto): at him, his turn, 60 ticks, Collision\pl030Shl group 4 (a 13.5 m sphere 12 m
// ahead, 2 m behind) with .atk entry 7 (no damage: it only finds them), through; one slash effect 0x1E placed at random in
// Zetto_EffectBoxRange (10 m x 5 m) around it. Each enemy it touches gets a damage shell (uPlVergilShell_ZettoDamage) at
// the hit, following the enemy's centre: after BeginColFrame0-1 (20-30) ticks effect 0x42 on it and LoopColCount (4) hits
// of group 5 (a 5 cm sphere) entry 8 (135) every LoopColFrame (5); at the hold, entry 11 (the hold) for 30; at its
// impact, entry 12 (1100) for 30 and effect 0x20 on the enemy, then it ends.
// SE's setShellCollision(atk entry, col group, ...) puts the entry first; the hook's set_collision takes the group first.
// Not ported: the hold's freeze (SE's ATKX slow rate has no DX9 reader), effect 0x42 ending at the impact (it fades
// with its shell 30 ticks later), sounds (V7), the DT / costume variants of the effects.
#include "vergil.hpp"

#include <cmath>

namespace {

constexpr float kTurn = 0.41887903f;   // setLockOnTargetAngle's 24 degrees a tick
constexpr uint32_t kMotionStart = 0x121, kMotionFinish = 0x122;
// rPlayerParamVergil::mYamato (chartbl\pl030param; Vibed/RE/pl030param_fields.json)
constexpr float kWaitFrame = 82.0f, kCreateShellFrame = 10.0f, kEnemyFixFrame = 60.0f, kFinishFrame = 108.0f;
constexpr float kBeginCol0 = 20.0f, kBeginCol1 = 30.0f, kLoopColFrame = 5.0f, kFinishCol0 = 5.0f, kFinishCol1 = 25.0f;
constexpr int kLoopColCount = 4;
constexpr float kBoxRange[3] = {1000.0f, 0.0f, 500.0f};
constexpr float kShellLife = 60.0f;
// its effects' variant (getEffectGroupFlag: 1 << (charge x 10 + Concentration + 3 x DT), bit 31 = the normal costume):
// SE needs max Concentration for the move (etc 18), so its effects play that variant (Concentration 2); with the base
// one (bit 0) most of the afterimage lines were off (the user, 2026-12-06: "no after images")
constexpr uint32_t kGroup = 0x80000004u;
// he vanishes at 0x121's end: its dash runs on frames 80-97 (the hips 3 m forward, no root motion); his hurt / push
// slots go off at 78, and hiding him there cut the dash (the user, 2026-12-06: "he disappears too early before the dash
// ends")
// Collision\pl030Shl groups / pl030Shl.atk entries
constexpr int kGroupArea = 4, kGroupEnemy = 5, kAtkFind = 7, kAtkSlash = 8, kAtkHold = 11, kAtkImpact = 12;

// the row (SE row 0, etc 18 dropped for testing): attr, id, level, command kind, command, weapon, style, etc, as, cancel
const uint32_t kRow[14] = {2, kIdJce, 7, 1, 0x51, 0xA, 0xFFFFFFFF, 0, 1, 0x03000001, 0, 0, 0, 0};

int g_area_cls = -1, g_dmg_cls = -1;

uint32_t g_seed = 0x2545F491u;
float rnd(float lo, float hi) { return lo + rnd_unit(g_seed) * (hi - lo); }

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

void dmg_impact_now(dmc4_shell s, DmgFields* d) {
    api->shells->set_collision(s, kGroupEnemy, kAtkImpact, 30.0f, 0);
    if (alive_enemy(d->target)) unit_fx(d->target, 0x20, kGroup);
    d->frame = 30.0f;
    d->phase = kImpact;
}

void dmg_update(dmc4_shell s, void* fp, float dt) {
    auto* d = static_cast<DmgFields*>(fp);
    if (d->target && alive_enemy(d->target)) {   // SE: the target's centre (a breakable stays where it was hit)
        float c[3];
        api->game->center(d->target, c);
        api->shells->set_pos(s, c);
    } else {
        d->target = nullptr;
        api->shells->set_pos(s, d->hit_pos);
    }
    switch (d->phase) {
    case kWait:
        d->frame -= dt;
        if (d->frame <= 0.0f) {
            d->col_count = kLoopColCount;
            d->frame = 0.0f;
            shell_fx(s, 0x42, true, kGroup);
            d->phase = kSlash;
        }
        break;
    case kSlash:
        if (d->col_count > 0) {
            d->frame -= dt;
            if (d->frame <= 0.0f) {
                d->frame = kLoopColFrame;
                --d->col_count;
                api->shells->set_collision(s, kGroupEnemy, kAtkSlash, kLoopColFrame, 0);
            }
        }
        break;
    case kImpactWait:
        d->frame -= dt;
        if (d->frame <= 0.0f) dmg_impact_now(s, d);
        break;
    case kImpact:
        d->frame -= dt;
        if (d->frame <= 0.0f) api->shells->end(s);
        break;
    default:
        break;
    }
}

// impactShell_DlashZetsuFixDamage: every damage shell of his holds its enemy
void hold_all(void* pl) {
    dmc4_shell list[32];
    const int n = api->shells->list(g_dmg_cls, pl, list, 32);
    for (int i = 0; i < n; ++i) {
        auto* d = static_cast<DmgFields*>(api->shells->fields(list[i]));
        if (!d) continue;
        api->shells->set_collision(list[i], kGroupEnemy, kAtkHold, 30.0f, 0);
        d->phase = kHold;
    }
}
// impactShell_DlashZetsuImpactDamage: the first at once, each next one 5-25 ticks after the start at random
void impact_all(void* pl) {
    dmc4_shell list[32];
    const int n = api->shells->list(g_dmg_cls, pl, list, 32);
    float wait = 0.0f;
    for (int i = 0; i < n; ++i) {
        auto* d = static_cast<DmgFields*>(api->shells->fields(list[i]));
        if (!d) continue;
        if (wait > 0.0f) {
            d->frame = wait;
            d->phase = kImpactWait;
        } else {
            dmg_impact_now(list[i], d);
        }
        wait = rnd(kFinishCol0, kFinishCol1);
    }
}

// ---- the main shell: finds the enemies ----
struct AreaFields {
    float age;
    uint8_t fx_done;
    uint8_t pad[3];
};

void area_update(dmc4_shell s, void* fp, float dt) {
    auto* a = static_cast<AreaFields*>(fp);
    if (!a->fx_done) {   // SE: one 0x1E (Zetto_EffectFrame 1) at a random point of the box, turned with him
        a->fx_done = 1;
        void* pl = api->shells->owner(s);
        float p[3];
        api->shells->get_pos(s, p);
        if (pl) {
            const float yaw = at<float>(pl, pf::kRotNow), c = std::cos(yaw), sn = std::sin(yaw);
            const float x = (rnd_unit(g_seed) - 0.5f) * kBoxRange[0], y = (rnd_unit(g_seed) - 0.5f) * kBoxRange[1],
                        z = (rnd_unit(g_seed) - 0.5f) * kBoxRange[2];
            const float pos[3] = {p[0] + x * c + z * sn, p[1] + y, p[2] - x * sn + z * c};
            const float q[4] = {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
            player_fx_stay(pl, 0x1E, pos, q, -1, kGroup);
        }
    }
    a->age += dt;
    if (a->age > kShellLife) api->shells->end(s);
}

void area_hit(dmc4_shell s, void*, const dmc4_shell_hit* hit) {
    if (!hit || !hit->victim) return;
    void* pl = api->shells->owner(s);
    if (!pl) return;
    dmc4_shell list[32];   // one damage shell per enemy
    const int n = api->shells->list(g_dmg_cls, pl, list, 32);
    for (int i = 0; i < n; ++i) {
        const auto* d = static_cast<DmgFields*>(api->shells->fields(list[i]));
        if (d && d->target == hit->victim) return;
    }
    const dmc4_shell ds = api->shells->spawn(g_dmg_cls, pl, hit->pos, 0.0f);
    if (auto* d = static_cast<DmgFields*>(api->shells->fields(ds))) {
        d->target = hit->victim;
        d->hit_pos[0] = hit->pos[0];
        d->hit_pos[1] = hit->pos[1];
        d->hit_pos[2] = hit->pos[2];
        d->frame = rnd(kBeginCol0, kBeginCol1);
        d->phase = kWait;
    }
}

void make_area(void* pl) {
    const float* p = &at<float>(pl, pf::kPos);
    const dmc4_shell s = api->shells->spawn(g_area_cls, pl, p, at<float>(pl, pf::kRotNow));
    if (s) api->shells->set_collision(s, kGroupArea, kAtkFind, kShellLife, 1);
}

// setZanzouEffect (normal costume): the afterimages ahead of his hips, turned with him
void afterimages(void* pl, VergilFields* f) {
    const float fr = frame(pl);
    const bool first = !(f->jce_flags & 0x10) && fr >= 96.0f, second = !(f->jce_flags & 0x20) && fr >= 89.0f;
    if (!first && !second) return;
    const float yaw = at<float>(pl, pf::kRotNow), sn = std::sin(yaw), c = std::cos(yaw);
    float hips[3];
    api->game->center(pl, hips);
    const float q[4] = {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
    auto ahead = [&](float d, float* out) { out[0] = hips[0] + sn * d; out[1] = hips[1]; out[2] = hips[2] + c * d; };
    float p200[3], p300[3], p400[3];
    ahead(200.0f, p200);
    ahead(300.0f, p300);
    ahead(400.0f, p400);
    if (first) {
        f->jce_flags |= 0x10;
        player_fx_stay(pl, 0x63, p200, q, kJceFxId, kGroup);
        player_fx_stay(pl, 0x65, p300, q, kJceFxId, kGroup);
        player_fx_stay(pl, 0x67, p200, q, kJceFxId, kGroup);
    }
    if (second) {
        f->jce_flags |= 0x20;
        player_fx_stay(pl, 0x64, p400, q, kJceFxId, kGroup);
        player_fx_stay(pl, 0x66, p400, q, kJceFxId, kGroup);
        player_fx_stay(pl, 0x68, hips, q, kJceFxId, kGroup);
    }
}

// his unit's UATTR_DRAW (cUnit +4, bit 11; sdk/cUnit.hpp): off = he isn't drawn
void set_drawn(void* pl, VergilFields* f, bool drawn) {
    uint32_t& w = at<uint32_t>(pl, 4);
    if (drawn) {
        if (f->jce_hidden) w |= 0x800u;
        f->jce_hidden = 0;
    } else if (!f->jce_hidden) {
        w &= ~0x800u;
        f->jce_hidden = 1;
    }
}

} // namespace

// an action change while he is hidden (a cancel, a hit) shows him again (slots.cpp set_action_upper)
void jce_show(void* pl, VergilFields* f) { set_drawn(pl, f, true); }

void jce_tick(void* pl, uint32_t) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, f);
    switch (phase) {
    case 0:
        snap(pl);
        api->players->set_motion(pl, kMotionStart, 4, 3.0f, 0.0f, 1.0f);   // SE: requestSetMotion + attribute 4
        clear_speed(pl);
        se_turn(pl, kTurn);
        open_cancels(pl);
        f->jce_flags = 0;
        set_drawn(pl, f, true);
        f->jce_timer2 = 0.0f;
        f->timer0 = f->timer1 = 0.0f;
        // the ground halo: SE id 11, killEffectId(11) at free0 (ours kJceHaloId); SE passes the ground's material
        // (getEfctMtrlFlg), which picks one of its surface variants (records 49 / 50, 63 / 64)
        player_fx_reg(pl, 0x1A, kJceHaloId, true, kGroup);
        ++phase;
        break;
    case 1:
        if (!(f->jce_flags & 1) && se_free(pl, f, 0x12)) {
            f->timer1 = kCreateShellFrame;
            f->jce_flags |= 1;
            // SE killEffectId(11) ends the ground halo (0x1A) at once; ours lets it fade (the user, 2026-12-06: it "ends too
            // abruptly")
            player_fx_end(pl, kJceHaloId);
        }
        if (!(f->jce_flags & 8) && se_free(pl, f, 0x14)) {
            player_fx_reg(pl, 0x58, kJceFxId, false, kGroup);
            f->jce_flags |= 8;
        }
        if (motion_end(pl)) {
            set_drawn(pl, f, false);   // ours: SE hides him by a means not found yet
            f->timer0 = kWaitFrame;
            f->jce_timer2 = kEnemyFixFrame;
            ++phase;
        }
        break;
    case 2:
        f->timer0 -= delta(pl);
        afterimages(pl, f);
        if (f->timer0 <= 0.0f) {
            api->players->set_motion(pl, kMotionFinish, 4, 3.0f, 0.0f, 1.0f);
            set_drawn(pl, f, true);
            f->jce_flags &= ~8u;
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
        if (!(f->jce_flags & 8) && se_free(pl, f, 0x14)) {
            player_fx_reg(pl, 0x59, kJceFxId, false, kGroup);
            f->jce_flags |= 8;
        }
        if (motion_end(pl)) {
            const float back = at<float>(pl, pf::kRotNow) + 3.14159265f;
            face(pl, std::atan2(std::sin(back), std::cos(back)));
            api->players->set_action_footwork(pl, 0.0f, 1);
            end_tick(pl, f);
            return;
        }
        break;
    default:
        break;
    }
    // the main shell, Zetto_CreateShellFrame ticks after free0
    if ((f->jce_flags & 1) && !(f->jce_flags & 2)) {
        f->timer1 -= delta(pl);
        if (f->timer1 <= 0.0f) {
            make_area(pl);
            f->jce_flags |= 2;
        }
    }
    // the hold, Zetto_EnemyFixFrame ticks after the first motion's end
    if (f->jce_timer2 > 0.0f) {
        f->jce_timer2 -= delta(pl);
        if (f->jce_timer2 <= 0.0f && !(f->jce_flags & 4)) {
            f->jce_flags |= 4;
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
    dmc4_shell_class dmg = {};
    dmg.size = sizeof dmg;
    dmg.name = "DSlashZetsuDamage";
    dmg.fields_size = sizeof(DmgFields);
    dmg.update = dmg_update;
    g_dmg_cls = api->shells->register_class(self, &dmg);
    if (g_area_cls < 0 || g_dmg_cls < 0) api->log(self, DMC4_LOG_ERROR, "Judgement Cut End's shell classes didn't register");
}
