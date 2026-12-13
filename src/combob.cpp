// combob.cpp: Combo B's marks (V4.6) and Rapid Slash's (SE uPlVergilShell_ComboB, mIsIAI; SE: DT only).
#include "vergil.hpp"

int g_mark_cls = -1;

// list 0x39 effects on a mark (shell_fx)
constexpr int kFxListImpact = 0x21;     // ec130_01v4: the impact's hit
constexpr int kFxListMark = 0x22;       // ec130_01v5: Combo B's mark
constexpr int kFxListUnused = 0x23;     // ec130_01v6: a shown mark that never impacted
constexpr int kFxListIaiMark = 0x7B;    // Rapid Slash's (DT) mark
// salts for seed_for, one per call site (the stagger adds the mark's order, the appear time the marks counted)
constexpr uint32_t kSaltImpactStagger = 0xCB0100, kSaltAppear = 0xCB0200;
constexpr int kListMax = 64;            // marks looked at when counting one enemy's

// the actions marks live through: Combo B, its impact, Rapid Slash (any form: its end sets off what's out)
static bool keeps_marks(uint32_t id) { return id == cb::kIdCombo || id == cb::kIdImpact || cb::is_rapid_slash(id); }

// SE impactShell_ComboB: Combo B's impact motion at frame 17; Rapid Slash's end motion at its free2 (work 10: frame
// 95 / 96), as he sheathes (SE moveAtck_Yamato_SprintIAI phase 3). The human form's marks: human_impact_now.
static bool impact_now(void* player) {
    const uint32_t motion = motion_word(player);
    const float now = frame(player);
    if ((int)motion == cb::kMotImpact) return now >= cb::kImpactFrame;
    if ((int)motion == cb::kMotRapidEnd || (int)motion == cb::kMotRapidDtEnd) {
        const float free2_frame = se_begin(motion, kSeFree2);
        return free2_frame >= 0.0f && now >= free2_frame;
    }
    return false;
}

// ours (the user, 2026-12-13: "fire off at the end of the dash rather than when he sheaths"): a human-form mark goes
// when the dash ends (the end motion starts), not at the end motion's free2; one made on the end motion itself (its
// hits up to kRapidEndMarkUntil are marked) once it has appeared, so a hit doesn't set off its own mark the same tick
static bool human_impact_now(void* player, const MarkFields* mark) {
    return (int)motion_word(player) == cb::kMotRapidEnd && mark->age >= mark->appear;
}

// the marks' sounds (style bank; SE uPlVergilShell_ComboB::update 0x50DDC0 mSeRoutine / impact 0x50E450): once a mark
// shows, AppearSEFrame (20) frames on 0x122 where it is (a Rapid Slash mark plays it as it shows), FireSEFrame (0) on
// 0x124 where it is, HitSEFrame (5) on its routine ends (the tag hit is mark_update's); 0x123 where it is at the impact.
// The frames are rPlayerParamVergil::mYamato ComboBEffect_AppearSEFrame / FireSEFrame / HitSEFrame (pl030param file
// offsets 208 / 210 / 212)
constexpr int kSoundMarkAppear = 0x122, kSoundMarkFire = 0x124, kSoundMarkImpact = 0x123;
constexpr float kMarkAppearSeFrame = 20.0f, kMarkFireSeFrame = 0.0f, kMarkHitSeFrame = 5.0f;

static void mark_sounds(dmc4_shell shell, MarkFields* mark, float step) {
    if (mark->sound_step == 0 || mark->sound_step >= 4) return;
    mark->sound_timer -= step;
    if (mark->sound_timer > 0.0f) return;
    switch (mark->sound_step) {
    case 1:
        if (!mark->iai) shell_sound_here(shell, mark->player, kSoundMarkAppear);
        mark->sound_timer = kMarkFireSeFrame;
        break;
    case 2:
        shell_sound_here(shell, mark->player, kSoundMarkFire);   // SE follows the mark: see shell_sound_here
        mark->sound_timer = kMarkHitSeFrame;
        break;
    default:
        break;
    }
    ++mark->sound_step;
}

// uPlVergilShell_ComboB::impact's hit: the impact group (atk 6, .col 3, 10 frames) and its effect
static void mark_go(dmc4_shell shell, MarkFields* mark) {
    mark->impact = 1;
    mark->pending = 0;
    mark->life = cb::kImpactLife;
    if (!mark->human) shell_fx(shell, kFxListImpact, false);   // human form: no extra hit effect (the user, 2026-12-13)
    shell_sound_here(shell, mark->player, kSoundMarkImpact);
    api->shells->set_collision(shell, cb::kImpactCol, mark->human ? cb::kHumanImpactAtk : cb::kImpactAtk, cb::kImpactLife, 1);
}

void mark_update(dmc4_shell shell, void* shell_fields, float step) {
    auto* mark = static_cast<MarkFields*>(shell_fields);
    float center[3];
    if (!target_center(mark->target, center)) { api->shells->end(shell); return; }
    api->shells->set_pos(shell, center);
    mark->age += step;
    mark_sounds(shell, mark, step);   // SE runs its sound routine whatever the mark's state
    if (mark->impact) {   // its impact group runs out
        mark->life -= step;
        if (mark->life <= 0.0f) api->shells->end(shell);
        return;
    }
    if (mark->pending) {   // SE kill(checkDT): a staggered Rapid Slash impact survives the action ending
        mark->impact_timer -= step;
        if (mark->impact_timer <= 0.0f) mark_go(shell, mark);
        return;
    }
    void* player = mark->player;
    if (!in_action(player, kActAttack) || !keeps_marks(at<uint32_t>(player, pf::kAtckId))) {
        if (mark->shown && !mark->human) shell_fx(shell, kFxListUnused, false);   // never impacted
        api->shells->end(shell);
        return;
    }
    if (!mark->shown && mark->age >= mark->appear) {   // the mark (Combo B's or Rapid Slash's)
        mark->shown = 1;
        if (!mark->human) shell_fx(shell, mark->iai ? kFxListIaiMark : kFxListMark, true);   // human form: no embedded blade
        if (mark->iai && !mark->human) shell_sound_here(shell, player, kSoundMarkAppear);
        mark->sound_step = 1;
        mark->sound_timer = kMarkAppearSeFrame;
    }
    if (!mark->iai && !mark->tagged && mark->age >= mark->appear + cb::kTagFrame) {   // Combo B's 0-damage tag
        mark->tagged = 1;
        api->shells->set_collision(shell, cb::kTagCol, cb::kTagAtk, 2.0f, 1);
    }
    if (mark->human ? human_impact_now(player, mark) : impact_now(player)) {   // SE impacts every mark, shown or not
        if (mark->iai && mark->delay > 0) {   // SE: (rand % 5 + 5) x the delay index frames later
            uint32_t seed = seed_for(player, kSaltImpactStagger + (uint32_t)mark->delay);
            mark->impact_timer = (float)(rnd_next(seed) % 5 + 5) * (float)mark->delay;
            mark->pending = 1;
        } else {
            mark_go(shell, mark);
        }
    }
}

// a hit of his: a mark on that enemy (up to 5). Combo B: its hits in motion 0x105. Rapid Slash (SE
// checkCreateShell_ComboB, atk 29 only; ours in human form too, the user 2026-12-13: "human-form rapid slash should
// also leave multi-hit attacks on enemies hit during the dash"): every enemy the move hits; SE marks its list of hit
// enemies on the dash every tick and on the start / end motions while free0 >= 10, so a hit on the end motion after
// that window (0x12A frame 22; human 0x11E by its own free0) isn't marked
void combob_on_hit(void* player, void* enemy) {
    if (g_mark_cls < 0 || !alive_enemy(enemy)) return;
    const uint32_t id = at<uint32_t>(player, pf::kAtckId), motion = motion_word(player);
    bool iai = false;
    if (id == cb::kIdRapidDt || id == cb::kIdRapidDtDash || id == cb::kIdRapid || id == cb::kIdRapidDash) {
        iai = true;
    } else if (id == cb::kIdRapidDtEnd) {
        const float now = frame(player), free0_frame = se_begin(motion, kSeFree0);
        iai = free0_frame < 0.0f || now < free0_frame || se_window(motion, kSeFree0, now) != nullptr;
        if (!iai) return;
    } else if (id == cb::kIdRapidEnd) {   // SE has no window here (0x11E's free0 is the Stinger jump's): the DT end's
        iai = frame(player) < cb::kRapidEndMarkUntil;
        if (!iai) return;
    } else if (id != cb::kIdCombo || (int)motion != cb::kMotCombo) {
        return;
    }
    dmc4_shell listed[kListMax];
    const int listed_count = api->shells->list(g_mark_cls, player, listed, kListMax);
    int on_enemy = 0;
    for (int index = 0; index < listed_count && index < kListMax; ++index) {
        auto* other = static_cast<MarkFields*>(api->shells->fields(listed[index]));
        if (other && other->target == enemy && !other->impact && !other->pending) ++on_enemy;
    }
    if (on_enemy >= cb::kMax) return;
    float center[3];
    if (!target_center(enemy, center)) return;
    const dmc4_shell shell = api->shells->spawn(g_mark_cls, player, center, at<float>(player, pf::kRotNow));
    if (auto* mark = static_cast<MarkFields*>(api->shells->fields(shell))) {
        mark->player = player;
        mark->target = enemy;
        mark->iai = iai ? 1 : 0;
        mark->human = (id == cb::kIdRapid || id == cb::kIdRapidDash || id == cb::kIdRapidEnd) ? 1 : 0;
        mark->delay = (int8_t)on_enemy;
        uint32_t seed = seed_for(player, kSaltAppear + (uint32_t)(listed_count + 1));
        const float latest = iai ? cb::kAppearMax * 5.0f : cb::kAppearMax;   // SE setup: Combo B 2-5 frames, Rapid Slash 2-25
        mark->appear = cb::kAppearMin + rnd_unit(seed) * (latest - cb::kAppearMin);
    }
}
