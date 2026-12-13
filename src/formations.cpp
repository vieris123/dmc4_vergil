// formations.cpp: the summoned swords' formations (V4.5): SE cSSwordCtrl's createSSwordCircle / Gale / Assault / Rain
// and their shells (uPlVergilShell_SSwordCircle 0x514E60, _SSwordGale 0x515760, _SSwordAssault 0x5137B0, _SSwordRain
// 0x516BD0), the Devil Trigger gauge they cost and which of them may be out together. Their commands are read in
// swords.cpp (form_inputs: the hold, the lever, Circle's release); slots.cpp's rows start them.
#include "vergil.hpp"

int g_form_cls = -1;


namespace {

// their sounds (style bank, through their owner's banks; the formation shells' setPhase / hitMessage / kill and
// uPlayerVergil's create / break functions; Vibed/RE/sound_use_vergil.md section 2), at the shell's place
constexpr int kSoundBreak = 0x123;          // a sword breaks / hits / ends (msse 291 df_genei_broken; also swords.cpp's)
constexpr int kSoundCircleMade = 0x125;     // createSSwordCircleEffect 0x4EDE50, on him
constexpr int kSoundGaleSpin = 0x127;       // Gale's first sword: the spin (phase 1), at the target's centre
constexpr int kSoundGalePull = 0x128;       // ... the pull-out (phase 2)
constexpr int kSoundAssaultMade = 0x129;    // createSSwordAssaultEffect 0x4EDEE0, on him
constexpr int kSoundFormShot = 0x12A;       // a Circle / Assault sword's shot, at the sword
constexpr int kSoundRainShown = 0x12B;      // Rain's first sword shows
constexpr int kSoundRainFall = 0x130;       // each Rain sword falls
constexpr int kSoundCircleBreak = 0x131;    // requestSSwordCircleBreakSe 0x4EDEA0: a Circle sword breaks
constexpr int kSoundCircleShotHim = 0x145;  // Circle's shot with mShotSound (the first sword released), on him

constexpr float kDegToRad = 0.0174533f, kFullTurn = 6.2831853f;
constexpr uint32_t kRainSeedSalt = 0x5bd1e995u;   // seed_for's salt for Rain's places

// Rain's airborne hold (form_hit): the struck enemy's state (uActor::mActorStatus: 1 ground, 2 air, 4 down)
constexpr uint32_t kStatusGroundOrDown = 1 | 4;

// a formation shell of his at pos3, facing his way, phase 1
dmc4_shell form_spawn(void* player, uint8_t kind, int index, const float pos[3]) {
    const dmc4_shell shell = api->shells->spawn(g_form_cls, player, pos, at<float>(player, pf::kRotNow));
    auto* form = static_cast<FormFields*>(api->shells->fields(shell));
    if (!form) return 0;
    form->player = player;
    form->kind = kind;
    form->index = (uint8_t)index;
    form->phase = 1;
    api->shells->set_model(shell, fm::kModel);
    return shell;
}

// the Devil Trigger gauge a formation is paid from: a Doppelganger pays from its owner's (the main session's rule,
// 2026-12-13: the clone's own gauge only drains)
void* gauge_holder(void* player) {
    void* owner = api->players->clone_owner(player);
    return owner ? owner : player;
}

} // namespace

float gauge(void* player) { return at<float>(gauge_holder(player), pf::kDtGauge); }
void spend(void* player) {
    float& dt_gauge = at<float>(gauge_holder(player), pf::kDtGauge);
    dt_gauge = dt_gauge > fm::kCost ? dt_gauge - fm::kCost : 0.0f;
}

// the shells of one formation kind of his
int forms(void* player, uint8_t kind, dmc4_shell* out, int max) {
    dmc4_shell all[96];
    const int listed = api->shells->list(g_form_cls, player, all, 96);
    int found = 0;
    for (int index = 0; index < listed && index < 96; ++index) {
        auto* form = static_cast<FormFields*>(api->shells->fields(all[index]));
        if (form && form->kind == kind) {
            if (out && found < max) out[found] = all[index];
            ++found;
        }
    }
    return found;
}

// the target's centre (alive), else false
bool target_center(void* unit, float center[3]) {
    if (!alive_enemy(unit)) return false;
    api->game->center(unit, center);
    return true;
}

// the etc checks (SE checkAtckEtcSub 6-9): the gauge, a target, which formations may be out together
bool form_allowed(void* player, VergilFields* fields, uint8_t kind) {
    if (gauge(player) < fm::kCost) return false;
    const bool gale = forms(player, fm::kGale, nullptr, 0) > 0, assault = forms(player, fm::kAssault, nullptr, 0) > 0,
               rain = forms(player, fm::kRain, nullptr, 0) > 0;
    switch (kind) {
    case fm::kCircle: return fields->circle_enable && forms(player, fm::kCircle, nullptr, 0) == 0;
    case fm::kGale: return lock_pick(player, true, true) && !gale && !assault && !rain;
    case fm::kAssault: return !gale && !assault && !rain;
    case fm::kRain: return lock_pick(player, true, true) && !rain && !gale && !assault;
    }
    return false;
}

// createSSwordCircle / Gale / Assault / Rain (cSSwordCtrl::checkShot), then the gauge
void form_create(void* player, uint8_t kind) {
    const float* position = unit_pos(player);
    const float yaw = at<float>(player, pf::kRotNow);
    void* target = lock_pick(player, true, true).unit;
    switch (kind) {
    case fm::kCircle:
        player_fx(player, 0x3A);   // the summon on him
        play_sound(player, kBankStyle, kSoundCircleMade);
        for (int index = 0; index < fm::kCirNum; ++index) {
            const dmc4_shell shell = form_spawn(player, kind, index, position);
            if (auto* form = static_cast<FormFields*>(api->shells->fields(shell))) {
                form->angle = yaw + kFullTurn * index / fm::kCirNum;
                form->radius = fm::kCirRMin;
                form->frame = fm::kCirFrame;
                form->hits = fm::kCirHits;
                form->speed = fm::kCirSpeed;
            }
        }
        break;
    case fm::kGale: {
        float center[3];
        if (!target_center(target, center)) return;
        // SE setPhase(1): the first sword's spin, at the centre
        play_sound(player, kBankStyle, kSoundGaleSpin, nullptr, -1, center);
        for (int index = 0; index < fm::kGaleNum; ++index) {
            const dmc4_shell shell = form_spawn(player, kind, index, center);
            shell_fx(shell, 0x36, true);   // its aura
            if (auto* form = static_cast<FormFields*>(api->shells->fields(shell))) {
                form->target = target;
                form->angle = kFullTurn * index / fm::kGaleNum;
                form->radius = fm::kGaleRadius;
                form->speed = fm::kGaleRotSpeed;
                form->frame = fm::kGaleRotFrame;
            }
        }
        break;
    }
    case fm::kAssault:
        play_sound(player, kBankStyle, kSoundAssaultMade);
        for (int index = 0; index < fm::kAsNum; ++index) {
            const dmc4_shell shell = form_spawn(player, kind, index, position);
            if (auto* form = static_cast<FormFields*>(api->shells->fields(shell))) {
                // pairs, mirrored, from the up spot to the down spot
                const float share = (float)(index / 2) / (fm::kAsNum / 2), side = (index & 1) ? -1.0f : 1.0f;
                for (int axis = 0; axis < 3; ++axis)
                    form->pos[axis] = fm::kAsUp[axis] + (fm::kAsDown[axis] - fm::kAsUp[axis]) * share;
                form->pos[0] *= side;
                form->target = target;
                form->frame = fm::kAsShotFrame;
                shell_fx(shell, 0x3B, true);   // it appears
                shell_fx(shell, 0x3C, true);   // its aura
            }
        }
        break;
    case fm::kRain: {
        float center[3];
        if (!target_center(target, center)) return;
        // createSSwordRain 0x4F6070: place 0 = the centre, then rings at 100 cm + SSwordRain_Range (60) each, at angles
        // 90 down to 0 in steps of 90 / 45 / 30 / 15, every point +-100 cm at random and mirrored into the other
        // quadrants (4 + 8 + 12 + 24 places). Only the first SSwordRain_AppNum (24 at level 2) places are used, in a
        // random order: the centre and the inner rings. Until 2026-12-05 ours had no centre and drew 24 of all 48 ring
        // places, so half fell 2.2-2.8 m out (the user: "it also occasionally misses").
        uint32_t seed = seed_for(player, kRainSeedSalt);
        float spots[49][2] = {};
        int spot_count = 1;
        float step = 90.0f, ring_radius = 100.0f;
        const float next_step[4] = {45.0f, 30.0f, 15.0f, 15.0f};
        for (int ring = 0; ring < 4; ++ring) {
            const int steps = (int)(90.0f / step);
            for (int step_index = 0; step_index <= steps && spot_count < 49; ++step_index) {
                const float angle = (90.0f - step * step_index) * kDegToRad;
                const float spot_x = std::cos(angle) * ring_radius + (rnd_unit(seed) * 200.0f - 100.0f);
                const float spot_z = std::sin(angle) * ring_radius + (rnd_unit(seed) * 200.0f - 100.0f);
                spots[spot_count][0] = spot_x; spots[spot_count][1] = spot_z; ++spot_count;
                if (step_index != 0 && spot_count < 49) {
                    spots[spot_count][0] = -spot_x; spots[spot_count][1] = spot_z; ++spot_count;
                }
                if (step_index != steps && spot_count < 49) {
                    spots[spot_count][0] = spot_x; spots[spot_count][1] = -spot_z; ++spot_count;
                }
                if (step_index != 0 && step_index != steps && spot_count < 49) {
                    spots[spot_count][0] = -spot_x; spots[spot_count][1] = -spot_z; ++spot_count;
                }
            }
            step = next_step[ring];
            ring_radius += fm::kRainRing;
        }
        const int used = fm::kRainNum < spot_count ? fm::kRainNum : spot_count;
        for (int index = 0; index < fm::kRainNum; ++index) {
            // a random unused place of the first `used`
            const int pick = index + (int)(rnd_next(seed) % (uint32_t)(used - index));
            std::swap(spots[index][0], spots[pick][0]);
            std::swap(spots[index][1], spots[pick][1]);
            const float pos[3] = {center[0] + spots[index][0], center[1] + fm::kRainHeight + fm::kRainSky,
                                  center[2] + spots[index][1]};
            const dmc4_shell shell = form_spawn(player, kind, index, pos);
            if (auto* form = static_cast<FormFields*>(api->shells->fields(shell))) {
                std::memcpy(form->pos, pos, 12);
                form->target = target;
                form->frame = 10.0f;   // phase 1: hidden 10 frames
                api->shells->show(shell, 0);
                const float down[3] = {0.0f, -1.0f, 0.0f};
                api->shells->look_along(shell, down);
            }
        }
        break;
    }
    }
    spend(player);
    // every formation clears mIsEnableCircle (a Circle needs the gun released again: form_inputs)
    if (VergilFields* fields = fields_of(player)) fields->circle_enable = 0;
}

// ---- the formation shells ----
void circle_place(dmc4_shell shell, FormFields* form) {
    const float* position = unit_pos(form->player);
    const float height = position[1] + fm::kCirHeight + std::sin(form->bob * kDegToRad + form->index) * fm::kCirSwingH;
    const float pos[3] = {position[0] + std::sin(form->angle) * form->radius, height,
                          position[2] + std::cos(form->angle) * form->radius};
    api->shells->set_pos(shell, pos);
    // SE update 0x514460: setAngle(calcAngleX(centre, sword) x mRotationSpeed, mRotY, 0): the blade points out from him,
    // tilted along the line from the circle's centre (its bob) while it spins, level once the spin has stopped. Until
    // 2026-12-05 it pointed along its way round (the user: "tangential to the circle instead of facing outwards").
    const float spin = std::fmin(std::fmax(form->speed / fm::kCirSpeed, 0.0f), 1.0f);
    const float rise = height - (position[1] + fm::kCirHeight);
    const float pitch = std::atan2(rise, form->radius > 1.0f ? form->radius : 1.0f) * spin;
    const float outward[3] = {std::sin(form->angle), std::tan(pitch), std::cos(form->angle)};
    api->shells->look_along(shell, outward);
}
void circle_update(dmc4_shell shell, FormFields* form, float dt) {
    form->bob += fm::kCirSwingW * dt * 6.0f;
    switch (form->phase) {
    case 1:   // spread out, then spin; a new hit group each turn
        form->radius = fm::kCirRMax;
        form->phase = 2;
        form->dist = 0.0f;
        shell_fx(shell, 0x17, true);   // its aura
        api->shells->set_collision(shell, fm::kCirCol, fm::kCirAtk, 360.0f / fm::kCirSpeed, 1);
        [[fallthrough]];
    case 2:
        form->angle += form->speed * kDegToRad * dt;
        form->dist += form->speed * dt;
        if (form->dist >= 360.0f) {
            form->dist -= 360.0f;
            api->shells->set_collision(shell, fm::kCirCol, fm::kCirAtk, 360.0f / fm::kCirSpeed, 1);
        }
        circle_place(shell, form);
        form->frame -= dt;
        if (form->frame <= 0.0f) {   // its time is up: it breaks (SE setPhase(8))
            shell_fx(shell, 0x18, false);
            shell_sound_here(shell, form->player, kSoundCircleBreak);
            api->shells->end(shell);
        }
        break;
    case 3:   // setPreShoot: the spin stops, a frame's wait
        form->speed = form->speed > 0.0f ? form->speed - fm::kCirSpeed / fm::kCirRotStop * dt : 0.0f;
        form->angle += (form->speed > 0.0f ? form->speed : 0.0f) * kDegToRad * dt;
        circle_place(shell, form);
        form->frame -= dt;
        if (form->frame <= -fm::kCirStopWait) { form->phase = 4; api->shells->clear_collision(shell); }
        break;
    case 4:   // wait for the gun to go up, then each in its turn
        circle_place(shell, form);
        if (!gun_held(form->player)) { form->phase = 5; form->frame = fm::kCirOrder[form->index % 8] * fm::kCirDelay; }
        break;
    case 5:
        circle_place(shell, form);
        form->frame -= dt;
        if (form->frame <= 0.0f) { form->phase = 6; form->frame = fm::kCirPullFrame; form->timer = 0.0f; }
        break;
    case 6:   // pulled in
        form->radius -= fm::kCirPullSpeed * std::pow(fm::kCirPullRate, form->timer) * dt;
        form->timer += dt;
        circle_place(shell, form);
        form->frame -= dt;
        if (form->frame <= 0.0f) {   // and shot out
            form->dir[0] = std::sin(form->angle); form->dir[1] = 0.0f; form->dir[2] = std::cos(form->angle);
            api->shells->look_along(shell, form->dir);
            const float velocity[3] = {form->dir[0] * fm::kCirShotSpeed, 0.0f, form->dir[2] * fm::kCirShotSpeed};
            api->shells->set_velocity(shell, velocity, 1);
            api->shells->set_collision(shell, fm::kCirShotCol, fm::kCirShotAtk, 9999.0f, 0);
            shell_fx(shell, 0x3D, true);   // the shot
            shell_sound_here(shell, form->player, kSoundFormShot);
            if (form->shot_sound) play_sound(form->player, kBankStyle, kSoundCircleShotHim);
            form->phase = 7;
            form->timer = 0.0f;
        }
        break;
    case 7:
        form->timer += dt;
        if (form->timer * fm::kCirShotSpeed > fm::kCirRange) { shell_fx(shell, 0x10, false); api->shells->end(shell); }
        break;
    }
}

void gale_update(dmc4_shell shell, FormFields* form, float dt) {
    float center[3];
    if (form->phase < 3 && !target_center(form->target, center)) { api->shells->end(shell); return; }
    if (form->phase < 3) std::memcpy(form->pos, center, 12);   // the centre it closes on
    switch (form->phase) {
    case 1:   // spin round the target until its time is up and the gun is released
        form->angle += form->speed * kDegToRad * dt;
        form->speed *= std::pow(fm::kGaleRotRate, dt);
        form->frame -= dt;
        if (form->frame <= 0.0f && !gun_held(form->player)) {
            form->phase = 2;
            form->frame = fm::kGalePullFrame;
            form->timer = 0.0f;
            if (form->index == 0)   // SE setPhase(2)
                play_sound(form->player, kBankStyle, kSoundGalePull, nullptr, -1, form->pos);
        }
        break;
    case 2:   // pulled out
        form->radius += fm::kGalePullSpeed * std::pow(fm::kGalePullRate, form->timer) * dt;
        form->timer += dt;
        form->angle += form->speed * kDegToRad * dt;
        form->frame -= dt;
        if (form->frame <= 0.0f) { form->phase = 3; form->timer = 0.0f; shell_fx(shell, 0x37, true); }   // the trail
        break;
    case 3:   // fly in (index 0 waits at the centre until its groups go: it gets there in ~5 frames, ColFrame is 6)
        form->radius -= fm::kGaleFly * dt;
        if (form->index == 0 && form->radius < 0.0f) form->radius = 0.0f;
        form->timer += dt;
        // index 0: the blow ring + the core at the centre
        if (form->index == 0 && !form->armed && form->timer >= fm::kGaleColFrame) {
            form->armed = 1;
            api->shells->set_pos(shell, form->pos);
            shell_fx(shell, 0x39, false);   // the hit at the centre
            api->shells->set_collision(shell, fm::kGaleBlowCol, fm::kGaleBlowAtk, 30.0f, 1);
            api->shells->set_collision(shell, fm::kGaleCoreCol, fm::kGaleCoreAtk, 3.0f, 1);
            form->phase = 4;
            form->frame = 30.0f;
            return;
        }
        if (form->index != 0 && (form->radius <= 0.0f || form->timer * fm::kGaleFly > fm::kGaleFlyLen)) {
            shell_fx(shell, 0x38, false);   // it goes
            api->shells->end(shell);
            return;
        }
        break;
    case 4:   // index 0: its groups run out
        form->frame -= dt;
        if (form->frame <= 0.0f) api->shells->end(shell);
        return;
    }
    const float pos[3] = {form->pos[0] + std::sin(form->angle) * form->radius, form->pos[1],
                          form->pos[2] + std::cos(form->angle) * form->radius};
    api->shells->set_pos(shell, pos);
    const float inward[3] = {-std::sin(form->angle), 0.0f, -std::cos(form->angle)};
    api->shells->look_along(shell, inward);
}

// toward the target's centre, else along his facing
void assault_aim(dmc4_shell shell, FormFields* form) {
    float center[3];
    shell_aim_at(shell, form->player, target_center(form->target, center) ? center : nullptr, form->dir);
}
void assault_update(dmc4_shell shell, FormFields* form, float dt) {
    if (form->phase <= 3) {   // in its spot beside / behind him (his yaw), aiming
        float pos[3];
        offset_by_yaw(unit_pos(form->player), at<float>(form->player, pf::kRotNow), form->pos, pos);
        api->shells->set_pos(shell, pos);
        assault_aim(shell, form);
    }
    switch (form->phase) {
    case 1:   // waits ShotFrame, and for the gun to go up
        form->frame -= dt;
        if (form->frame <= 0.0f && !gun_held(form->player)) {
            form->phase = 3;
            form->frame = form->index * fm::kAsInterval;
        }
        break;
    case 3:
        form->frame -= dt;
        if (form->frame <= 0.0f) { form->phase = 4; form->frame = fm::kAsPullFrame; form->timer = 0.0f; }
        break;
    case 4: {   // pulled back against its aim, then the shot
        float pos[3];
        api->shells->get_pos(shell, pos);
        const float pull = fm::kAsPullSpeed * std::pow(fm::kAsPullRate, form->timer) * dt;
        for (int axis = 0; axis < 3; ++axis) pos[axis] -= form->dir[axis] * pull;
        api->shells->set_pos(shell, pos);
        form->timer += dt;
        form->frame -= dt;
        if (form->frame <= 0.0f) {
            float velocity[3];
            for (int axis = 0; axis < 3; ++axis) velocity[axis] = form->dir[axis] * fm::kAsSpeed;
            api->shells->set_velocity(shell, velocity, 1);
            api->shells->set_collision(shell, fm::kAsCol, fm::kAsAtk, 9999.0f, 1);   // level 2: it pierces
            shell_fx(shell, 0x3D, true);   // the shot
            shell_sound_here(shell, form->player, kSoundFormShot);
            form->phase = 5;
            form->timer = 0.0f;
        }
        break;
    }
    case 5:
        form->timer += dt;
        if (form->timer * fm::kAsSpeed > fm::kAsRange) { shell_fx(shell, 0x3E, false); api->shells->end(shell); }
        break;
    }
}

void rain_update(dmc4_shell shell, FormFields* form, float dt) {
    switch (form->phase) {
    case 1:   // hidden a moment
        form->frame -= dt;
        if (form->frame <= 0.0f) {   // shown, its aura
            form->phase = 2;
            api->shells->show(shell, 1);
            shell_fx(shell, 0x3F, true);
            if (form->index == 0) shell_sound_here(shell, form->player, kSoundRainShown);
        }
        break;
    case 2:   // shown, waiting for the gun to go up
        if (!gun_held(form->player)) { form->phase = 3; form->frame = form->index * fm::kRainDraw; }
        break;
    case 3:
        form->frame -= dt;
        if (form->frame <= 0.0f) { form->phase = 4; form->frame = fm::kRainPullFrame; }
        break;
    case 4: {   // rises, then falls
        float pos[3];
        api->shells->get_pos(shell, pos);
        pos[1] += fm::kRainPullSpeed * dt;
        api->shells->set_pos(shell, pos);
        form->frame -= dt;
        if (form->frame <= 0.0f) {
            const float velocity[3] = {0.0f, -fm::kRainFall, 0.0f};
            api->shells->set_velocity(shell, velocity, 1);
            api->shells->set_collision(shell, fm::kRainCol, fm::kRainAtk, 30.0f, 1);
            shell_fx(shell, 0x40, true);   // the fall's trail
            shell_sound_here(shell, form->player, kSoundRainFall);
            form->phase = 5;
            form->timer = 0.0f;
        }
        break;
    }
    case 5:
        form->timer += dt;
        if (form->timer > 40.0f) api->shells->end(shell);   // fell past everything
        break;
    case 6:   // in the ground
        form->frame -= dt;
        if (form->frame <= 0.0f) {   // SE kill: the break effect and 0x123
            shell_fx(shell, 0x18, false);
            shell_sound_here(shell, form->player, kSoundBreak);
            api->shells->end(shell);
        }
        break;
    }
}

void form_update(dmc4_shell shell, void* fields_memory, float dt) {
    auto* form = static_cast<FormFields*>(fields_memory);
    switch (form->kind) {
    case fm::kCircle: circle_update(shell, form, dt); break;
    case fm::kGale: gale_update(shell, form, dt); break;
    case fm::kAssault: assault_update(shell, form, dt); break;
    case fm::kRain: rain_update(shell, form, dt); break;
    }
}

// Rain on an airborne enemy (ours, the user 2026-12-05: "should suspend enemies if they're in mid-air instead of pushing
// them down for every hit"): SE gives it only the damage entry, whose slow timer 0 ends any freeze, and its GROUND blown
// type slams it once its blown gauge fills. Here the hit keeps its damage but takes its slow from the freeze entry (the
// group's mpAttackStatusSrc, which HitSlow reads after this callback), so every sword holds it in the air; it falls when
// the rain is over (API 24 group_use_entry).
static void rain_hold_in_air(const dmc4_shell_hit* hit) {
    if (hit->own_group) api->game->group_use_entry(hit->own_group, fm::kRainPinAtk);
}

void form_hit(dmc4_shell shell, void* fields_memory, const dmc4_shell_hit* hit) {
    auto* form = static_cast<FormFields*>(fields_memory);
    switch (form->kind) {
    case fm::kCircle:   // each hit wears the circle down; the shot breaks on its first
        if (form->phase == 7) {
            shell_fx(shell, 0x0F, false);
            shell_sound_here(shell, form->player, kSoundBreak);   // SE hitMessage in phase 7
            api->shells->end(shell);
            break;
        }
        if (--form->hits <= 0) {
            shell_fx(shell, 0x18, false);
            shell_sound_here(shell, form->player, kSoundCircleBreak);   // SE setPhase(8) through requestSSwordCircleBreakSe
            api->shells->end(shell);
        }
        break;
    case fm::kAssault:   // SE hitMessage: 0x123 on every hit (it pierces on)
        shell_sound_here(shell, form->player, kSoundBreak);
        break;
    case fm::kRain: {   // uPlVergilShell_SSwordRain::hitMessage 0x516920 + updateHitPhase
        if (!alive_enemy(hit->victim)) break;
        if (api->game->actor_status(hit->victim) & kStatusGroundOrDown) {
            // SE: a grounded enemy (mLand or AS_GROUND) is pinned: the freeze entry (sdk/HitSlow)
            if (!form->pin) {
                form->pin = 1;
                api->shells->set_collision(shell, fm::kRainCol, fm::kRainPinAtk, 2.0f, 1);
            }
        } else {
            rain_hold_in_air(hit);
        }
        break;
    }
    default:
        break;
    }
}
void form_wall(dmc4_shell shell, void* fields_memory, const float*, const float*) {
    auto* form = static_cast<FormFields*>(fields_memory);
    if (form->kind == fm::kRain && form->phase == 5) {   // stuck in the ground
        shell_fx(shell, 0x41, false);   // the ground hit
        api->shells->clear_collision(shell);
        form->phase = 6;
        form->frame = fm::kRainGround;
        return;
    }
    shell_fx(shell, form->kind == fm::kAssault ? 0x14 : 0x0F, false);   // it breaks on the stage
    api->shells->end(shell);
}
