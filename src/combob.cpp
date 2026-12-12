// combob.cpp: Combo B's marks (V4.6) and Rapid Slash's (SE uPlVergilShell_ComboB, mIsIAI; SE: DT only).
#include "vergil.hpp"

int g_mark_cls = -1;

// the actions marks live through: Combo B, its impact, Rapid Slash (any form: its end sets off what's out)
static bool keeps_marks(uint32_t id) {
    return id == cb::kIdCombo || id == cb::kIdImpact || id == cb::kIdRapid || id == cb::kIdRapidDash ||
           id == cb::kIdRapidEnd || id == cb::kIdRapidDt || id == cb::kIdRapidDtDash || id == cb::kIdRapidDtEnd;
}

// SE impactShell_ComboB: Combo B's impact motion at frame 17; Rapid Slash's end motion at its free2 (work 10: frame
// 95 / 96), in either form (SE moveAtck_Yamato_SprintIAI phase 3)
static bool impact_now(void* pl) {
    const uint32_t m = motion_word(pl);
    const float fr = frame(pl);
    if ((int)m == cb::kMotImpact) return fr >= cb::kImpactFrame;
    if ((int)m == cb::kMotRapidEnd || (int)m == cb::kMotRapidDtEnd) {
        const float at = se_begin(m, 0x14);
        return at >= 0.0f && fr >= at;
    }
    return false;
}

// the marks' sounds (style bank; SE uPlVergilShell_ComboB::update 0x50DDC0 mSeRoutine / impact 0x50E450): once a mark
// shows, AppearSEFrame (20) frames on 0x122 where it is (a Rapid Slash mark plays it as it shows), FireSEFrame (0) on
// 0x124 following it, HitSEFrame (5) on its routine ends (the tag hit is mark_update's); 0x123 where it is at the impact.
// The frames are rPlayerParamVergil::mYamato ComboBEffect_AppearSEFrame / FireSEFrame / HitSEFrame (pl030param file
// offsets 208 / 210 / 212)
constexpr int kSoundMarkAppear = 0x122, kSoundMarkFire = 0x124, kSoundMarkImpact = 0x123;
constexpr float kMarkAppearSeFrame = 20.0f, kMarkFireSeFrame = 0.0f, kMarkHitSeFrame = 5.0f;

static void mark_sound_where(dmc4_shell s, const MarkFields* m, int id) {
    float mark_pos[3];
    if (api->shells->get_pos(s, mark_pos)) play_sound(m->player, kBankStyle, id, nullptr, -1, mark_pos);
}

static void mark_sounds(dmc4_shell s, MarkFields* m, float dt) {
    if (m->sound_step == 0 || m->sound_step >= 4) return;
    m->sound_timer -= dt;
    if (m->sound_timer > 0.0f) return;
    switch (m->sound_step) {
    case 1:
        if (!m->iai) mark_sound_where(s, m, kSoundMarkAppear);
        m->sound_timer = kMarkFireSeFrame;
        break;
    case 2:
        mark_sound_where(s, m, kSoundMarkFire);   // at the mark's place (a sound following a deleted shell would read it)
        m->sound_timer = kMarkHitSeFrame;
        break;
    default:
        break;
    }
    ++m->sound_step;
}

// uPlVergilShell_ComboB::impact's hit: the impact group (atk 6, .col 3, 10 frames) and its effect (#0x21 ec130_01v4)
static void mark_go(dmc4_shell s, MarkFields* m) {
    m->impact = 1;
    m->pending = 0;
    m->life = cb::kImpactLife;
    if (!m->human) shell_fx(s, 0x21, false);   // human form: no extra hit effect (the user, 2026-12-13)
    mark_sound_where(s, m, kSoundMarkImpact);
    api->shells->set_collision(s, cb::kImpactCol, m->human ? cb::kHumanImpactAtk : cb::kImpactAtk, cb::kImpactLife, 1);
}

void mark_update(dmc4_shell s, void* fp, float dt) {
    auto* m = static_cast<MarkFields*>(fp);
    float c[3];
    if (!target_center(m->target, c)) { api->shells->end(s); return; }
    api->shells->set_pos(s, c);
    m->age += dt;
    mark_sounds(s, m, dt);   // SE runs its sound routine whatever the mark's state
    if (m->impact) {   // its impact group runs out
        m->life -= dt;
        if (m->life <= 0.0f) api->shells->end(s);
        return;
    }
    if (m->pending) {   // SE kill(checkDT): a staggered Rapid Slash impact survives the action ending
        m->impact_timer -= dt;
        if (m->impact_timer <= 0.0f) mark_go(s, m);
        return;
    }
    void* pl = m->player;
    const uint32_t id = at<uint32_t>(pl, pf::kAtckId);
    if (at<int>(pl, pf::kAction) != 12 || !keeps_marks(id)) {
        if (m->shown && !m->human) shell_fx(s, 0x23, false);   // never impacted (ec130_01v6)
        api->shells->end(s);
        return;
    }
    if (!m->shown && m->age >= m->appear) {   // the mark (Combo B #0x22 ec130_01v5; Rapid Slash #0x7B)
        m->shown = 1;
        if (!m->human) shell_fx(s, m->iai ? 0x7B : 0x22, true);   // human form: no embedded blade
        if (m->iai && !m->human) mark_sound_where(s, m, kSoundMarkAppear);
        m->sound_step = 1;
        m->sound_timer = kMarkAppearSeFrame;
    }
    if (!m->iai && !m->tagged && m->age >= m->appear + cb::kTagFrame) {   // Combo B's 0-damage tag
        m->tagged = 1;
        api->shells->set_collision(s, cb::kTagCol, cb::kTagAtk, 2.0f, 1);
    }
    if (impact_now(pl)) {   // SE impacts every mark, shown or not
        if (m->iai && m->delay > 0) {   // SE: (rand % 5 + 5) x the delay index frames later
            uint32_t seed = (uint32_t)(uintptr_t)fp ^ (uint32_t)api->frame_count() * 2654435761u;
            if (!seed) seed = 5;
            m->impact_timer = (float)(rnd_next(seed) % 5 + 5) * (float)m->delay;
            m->pending = 1;
        } else {
            mark_go(s, m);
        }
    }
}

// a hit of his: a mark on that enemy (up to 5). Combo B: its hits in motion 0x105. Rapid Slash (SE
// checkCreateShell_ComboB, atk 29 only; ours in human form too, the user 2026-12-13: "human-form rapid slash should
// also leave multi-hit attacks on enemies hit during the dash"): every enemy the move hits; SE marks its list of hit
// enemies on the dash every tick and on the start / end motions while free0 >= 10, so a hit on the end motion after
// that window (0x12A frame 22; human 0x11E by its own free0) isn't marked
void combob_on_hit(void* pl, void* enemy) {
    if (g_mark_cls < 0 || !alive_enemy(enemy)) return;
    const uint32_t id = at<uint32_t>(pl, pf::kAtckId), mo = motion_word(pl);
    bool iai = false;
    if (id == cb::kIdRapidDt || id == cb::kIdRapidDtDash || id == cb::kIdRapid || id == cb::kIdRapidDash) {
        iai = true;
    } else if (id == cb::kIdRapidDtEnd) {
        const float fr = frame(pl), from = se_begin(mo, 0x12);
        iai = from < 0.0f || fr < from || se_window(mo, 0x12, fr) != nullptr;
        if (!iai) return;
    } else if (id == cb::kIdRapidEnd) {   // SE has no window here (0x11E's free0 is the Stinger jump's): the DT end's
        iai = frame(pl) < cb::kRapidEndMarkUntil;
        if (!iai) return;
    } else if (id != cb::kIdCombo || (int)mo != cb::kMotCombo) {
        return;
    }
    dmc4_shell all[64];
    const int n = api->shells->list(g_mark_cls, pl, all, 64);
    int on = 0;
    for (int i = 0; i < n && i < 64; ++i) {
        auto* m = static_cast<MarkFields*>(api->shells->fields(all[i]));
        if (m && m->target == enemy && !m->impact && !m->pending) ++on;
    }
    if (on >= cb::kMax) return;
    float c[3];
    if (!target_center(enemy, c)) return;
    const dmc4_shell s = api->shells->spawn(g_mark_cls, pl, c, at<float>(pl, pf::kRotNow));
    if (auto* m = static_cast<MarkFields*>(api->shells->fields(s))) {
        m->player = pl;
        m->target = enemy;
        m->iai = iai ? 1 : 0;
        m->human = (id == cb::kIdRapid || id == cb::kIdRapidDash || id == cb::kIdRapidEnd) ? 1 : 0;
        m->delay = (int8_t)on;
        uint32_t seed = (uint32_t)api->frame_count() * 2654435761u ^ (uint32_t)(n + 1) * 40503u;
        if (!seed) seed = 3;
        const float hi = iai ? cb::kAppearMax * 5.0f : cb::kAppearMax;   // SE setup: Combo B 2-5 frames, Rapid Slash 2-25
        m->appear = cb::kAppearMin + rnd_unit(seed) * (hi - cb::kAppearMin);
    }
}
