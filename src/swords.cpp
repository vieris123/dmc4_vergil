// swords.cpp: the summoned swords (V4.3) and their formations (V4.5).
#include "vergil.hpp"

int g_sword_cls = -1;

// the swords' sounds (style bank, through their owner's banks; SE uPlVergilShell_SummonsSword::setPhase 0x518270 /
// hitMessage 0x517790 / setEfct 0x517370 / update 0x5189C0, the formation shells' setPhase / hitMessage / kill and
// uPlayerVergil's create / delete / break functions; Vibed/RE/sound_use_vergil.md section 2)
namespace {
constexpr int kSoundAppear = 0x122;        // a sword appears (msse 290 df_genri_appear)
constexpr int kSoundBreak = 0x123;         // a sword breaks / hits / ends (msse 291 df_genei_broken)
constexpr int kSoundShot = 0x124;          // the single sword's shot, following it
constexpr int kSoundCircleMade = 0x125;    // createSSwordCircleEffect 0x4EDE50, on him
constexpr int kSoundGaleSpin = 0x127;      // Gale's first sword: the spin (phase 1), at the target's centre
constexpr int kSoundGalePull = 0x128;      // ... the pull-out (phase 2)
constexpr int kSoundAssaultMade = 0x129;   // createSSwordAssaultEffect 0x4EDEE0, on him
constexpr int kSoundFormShot = 0x12A;      // a Circle / Assault sword's shot, following it
constexpr int kSoundRainShown = 0x12B;     // Rain's first sword shows
constexpr int kSoundRainFall = 0x130;      // each Rain sword falls
constexpr int kSoundCircleBreak = 0x131;   // requestSSwordCircleBreakSe 0x4EDEA0: a Circle sword breaks
constexpr int kSoundCircleRelease = 0x140; // deleteSSwordCircle 0x4F5E60: the release, on him
constexpr int kSoundCircleShotHim = 0x145; // Circle's shot with mShotSound (the first sword released), on him

// one-shots: where the shell is now (SE's &mPos requests), or following it (SE's (this, -1) requests)
void sound_where(dmc4_shell shell, int id) {
    void* owner = api->shells->owner(shell);
    float shell_pos[3];
    if (owner && api->shells->get_pos(shell, shell_pos)) play_sound(owner, kBankStyle, id, nullptr, -1, shell_pos);
}
// at the shell's place now, not following it: a sound following a unit keeps reading the unit's position, and a shell
// can be deleted before the sound ends (2026-12-13, after the joint-follow crash)
void sound_following(dmc4_shell shell, int id) {
    void* owner = api->shells->owner(shell);
    float shell_pos[3];
    if (owner && api->shells->get_pos(shell, shell_pos)) play_sound(owner, kBankStyle, id, nullptr, -1, shell_pos);
}
} // namespace


// where spot i is for him now: his position + SSword_Pos[i] turned by his yaw (x right, y up, z ahead)
void ss_spot(void* pl, int i, float out[3]) {
    const float* p = &at<float>(pl, pf::kPos);
    const float yaw = at<float>(pl, pf::kRotNow), c = std::cos(yaw), s = std::sin(yaw);
    const float* o = ss::kPos[i];
    out[0] = p[0] + o[0] * c + o[2] * s;
    out[1] = p[1] + o[1];
    out[2] = p[2] - o[0] * s + o[2] * c;
}

// calcVelocityForTarget 0x517B30: towards the lock-on (soft) target's point, else his facing
void sword_aim(dmc4_shell s, SwordFields* w) {
    float pos[3], d[3];
    api->shells->get_pos(s, pos);
    const uintptr_t t = lock_target(w->player, 1, 1);
    if (t) {
        const float* q = reinterpret_cast<const float*>(t + 0x10);
        d[0] = q[0] - pos[0]; d[1] = q[1] - pos[1]; d[2] = q[2] - pos[2];
    } else {
        const float yaw = at<float>(w->player, pf::kRotNow);
        d[0] = std::sin(yaw); d[1] = 0.0f; d[2] = std::cos(yaw);
    }
    const float n = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (n < 1e-3f) return;
    for (int k = 0; k < 3; ++k) w->dir[k] = d[k] / n;
    api->shells->look_along(s, w->dir);
}

void sword_update(dmc4_shell s, void* fp, float dt) {
    auto* w = static_cast<SwordFields*>(fp);
    switch (w->phase) {
    case 1:   // aim, then the shot (setPhase 2): straight, no homing; its hit group lasts the flight
        sword_aim(s, w);
        w->frame -= dt;
        if (w->frame <= 0.0f) {
            const float v[3] = {w->dir[0] * ss::kSpeed, w->dir[1] * ss::kSpeed, w->dir[2] * ss::kSpeed};
            api->shells->set_velocity(s, v, 1);
            api->shells->set_collision(s, ss::kCol[ss::kLv], ss::kAtk[ss::kLv], 9999.0f, 0);
            shell_fx(s, 0x0E, true);   // the trail
            sound_following(s, kSoundShot);
            w->time = 0.0f;
            w->max_time = ss::kRange[ss::kLv] / ss::kSpeed;
            w->phase = 2;
        }
        break;
    case 2:   // out of range: it vanishes
        w->time += dt;
        if (w->time > w->max_time) { shell_fx(s, 0x10, false); api->shells->end(s); }
        break;
    case 3:   // stuck: until its time is up or the enemy goes
        w->frame -= dt;
        if (w->frame <= 0.0f || !api->shells->stuck_to(s)) {
            shell_fx(s, 0x0F, false);
            sound_where(s, kSoundBreak);   // SE update: the stab's end, at its stuck place
            api->shells->end(s);
        }
        break;
    }
}

// hitMessage: it sticks where the struck body lets weapons stick (Lucifer's flag, SE isWeaponStick), else it breaks
void sword_hit(dmc4_shell s, void* fp, const dmc4_shell_hit* h) {
    auto* w = static_cast<SwordFields*>(fp);
    if (w->phase != 2) return;
    api->shells->set_velocity(s, nullptr, 0);
    api->shells->clear_collision(s);
    if (!h->victim || !h->can_stick) {
        shell_fx(s, 0x0F, false);   // it breaks (setEfct: 0x0F + SE 0x123)
        sound_where(s, kSoundBreak);
        api->shells->end(s);
        return;
    }
    api->shells->set_pos(s, h->pos);
    if (!api->shells->stick(s, h->victim, h->pos)) {
        api->shells->end(s);
        return;
    }
    w->phase = 3;
    w->frame = ss::kStabFrame[ss::kLv];
    // SSword_StabNumMax: with more stuck in this enemy, the one with the least time left goes
    dmc4_shell list[64];
    const int n = api->shells->list(g_sword_cls, w->player, list, 64);
    int stuck = 0;
    dmc4_shell oldest = 0;
    float least = 1e9f;
    for (int i = 0; i < n && i < 64; ++i) {
        auto* o = static_cast<SwordFields*>(api->shells->fields(list[i]));
        if (!o || o->phase != 3 || api->shells->stuck_to(list[i]) != h->victim) continue;
        ++stuck;
        if (o->frame < least) { least = o->frame; oldest = list[i]; }
    }
    if (stuck > ss::kStabMax && oldest) api->shells->end(oldest);
}

void sword_wall(dmc4_shell s, void* fp, const float*, const float*) {
    shell_fx(s, 0x0F, false);   // setWallHit / setEfct: it breaks on the stage
    sound_where(s, kSoundBreak);
    api->shells->end(s);
}


int g_form_cls = -1;

bool gun_held(void* pl) { return (at<uint32_t>(pl, pf::kBtnOn) & 0x2) != 0; }
bool lock_held(void* pl) { return (at<uint32_t>(pl, pf::kBtnOn) & 0x10) != 0; }
float gauge(void* pl) { return at<float>(pl, fm::kGauge); }
void spend(void* pl) { float& g = at<float>(pl, fm::kGauge); g = g > fm::kCost ? g - fm::kCost : 0.0f; }
// the shells of one formation kind of his
int forms(void* pl, uint8_t kind, dmc4_shell* out, int max) {
    dmc4_shell all[96];
    const int n = api->shells->list(g_form_cls, pl, all, 96);
    int k = 0;
    for (int i = 0; i < n && i < 96; ++i) {
        auto* w = static_cast<FormFields*>(api->shells->fields(all[i]));
        if (w && w->kind == kind) {
            if (out && k < max) out[k] = all[i];
            ++k;
        }
    }
    return k;
}
// the target's centre (alive), else false
bool target_center(void* u, float c[3]) {
    if (!alive_enemy(u)) return false;
    api->game->center(u, c);
    return true;
}
// the stick against the target: 0 at rest, 1 forward, 2 back, 3 sideways (SE checkCmdLever: against the lock-on
// target, else his facing)
int lever(void* pl) {
    if (!at<uint32_t>(pl, pf::kStickDir)) return 0;
    float ref = at<float>(pl, pf::kRotNow);
    lockon_yaw(pl, &ref);
    const float d = std::fabs(rad_clamp(at<float>(pl, pf::kStickYaw) - ref));
    return d < 0.785398f ? 1 : d > 2.356194f ? 2 : 3;
}

// the etc checks (SE checkAtckEtcSub 6-9): the gauge, a target, which formations may be out together
bool form_allowed(void* pl, VergilFields* f, uint8_t kind) {
    if (gauge(pl) < fm::kCost) return false;
    const bool gale = forms(pl, fm::kGale, nullptr, 0) > 0, assault = forms(pl, fm::kAssault, nullptr, 0) > 0,
               rain = forms(pl, fm::kRain, nullptr, 0) > 0;
    switch (kind) {
    case fm::kCircle: return f->circle_enable && forms(pl, fm::kCircle, nullptr, 0) == 0;
    case fm::kGale: return lock_target(pl, 1, 1) && !gale && !assault && !rain;
    case fm::kAssault: return !gale && !assault && !rain;
    case fm::kRain: return lock_target(pl, 1, 1) && !rain && !gale && !assault;
    }
    return false;
}

// Trick Forward (ours; slots.cpp): back, then forward within kRainCmd (15) frames of letting back go, then style with the
// stick still forward, at most kTrickFwdWindow frames after it got there (the user, 2026-12-12: the 15-frame grace was
// "a bit too sticky", whatever the stick did after). Checked in the row itself: forward reached on the press's own tick
// counts (form_inputs runs in the tick's update, and lock-on + forward Trick Up took that press)
constexpr float kTrickFwdWindow = 8.0f;
bool trick_forward_ready(void* player, const VergilFields* fields) {
    if (!lock_held(player) || lever(player) != 1) return false;
    if (fields->back_timer > 0.0f) return true;   // forward this very tick: form_inputs hasn't seen it yet
    return fields->rain_timer > fm::kRainCmd - kTrickFwdWindow;
}
void trick_forward_used(VergilFields* fields) {
    fields->rain_timer = 0.0f;   // the command is used up (no Heavy Rain from a gun press after it)
    fields->back_timer = 0.0f;
}

// the commands, each tick (SE's command checks: an ON60 command fires on the tick the hold reaches its frame)
void form_inputs(void* pl, VergilFields* f) {
    const float dt = delta(pl);
    const float before = f->gun_hold;
    const int lv = lever(pl);
    f->cmd = fm::kNone;
    if (gun_held(pl)) {
        f->gun_hold += dt;
    } else {
        if (f->gun_hold > 0.0f) f->circle_enable = 1;   // updateEnableCircle: set on the release
        f->gun_hold = 0.0f;
    }
    auto reached = [&](float n) { return before < n && f->gun_hold >= n; };
    if (lock_held(pl) && lv == 2 && reached(fm::kGalePush)) f->cmd = fm::kGale;
    else if (lock_held(pl) && lv == 1 && reached(fm::kAsPush)) f->cmd = fm::kAssault;
    else if (lv == 0 && reached(fm::kCirPush)) f->cmd = fm::kCircle;
    else if (lock_held(pl) && lv != 0 && reached(fm::kCirPushAny)) f->cmd = fm::kCircle;
    // Rain: back, then forward within 15 frames of letting back go, then the gun
    if (f->back_timer > 0.0f) f->back_timer -= dt;
    if (f->rain_timer > 0.0f) f->rain_timer -= dt;
    if (lock_held(pl) && lv == 2) f->back_timer = fm::kRainCmd;
    else if (lock_held(pl) && lv == 1 && f->back_timer > 0.0f) { f->rain_timer = fm::kRainCmd; f->back_timer = 0.0f; }
    // ... with the stick still forward and at most kTrickFwdWindow frames after it got there, as Trick Forward (the
    // user, 2026-12-13: Heavy Rain's input had "the same sticky grace period" as Trick Forward's)
    if (f->rain_timer > fm::kRainCmd - kTrickFwdWindow && lock_held(pl) && lv == 1 &&
        (at<uint32_t>(pl, pf::kBtnTrg) & 0x2)) {
        f->cmd = fm::kRain;
        f->rain_timer = 0.0f;
    }
    // Circle's delete (updateDeleteCircle 0x4F71B0): with a circle out, the gun released, then held 80 frames
    dmc4_shell cir[16];
    const int nc = forms(pl, fm::kCircle, cir, 16);
    if (!nc) { f->circle_released = 0; f->circle_push = 0.0f; return; }
    if (!gun_held(pl)) { f->circle_released = 1; f->circle_push = 0.0f; return; }
    if (!f->circle_released) return;
    f->circle_push += dt;
    if (f->circle_push >= fm::kCirPushShot) {   // deleteSSwordCircle: setPreShoot on each, the first marked for the
        bool marked = false;                     // release's whoosh at its shot (mShotSound); 0x140 on him
        for (int i = 0; i < nc && i < 16; ++i) {
            auto* w = static_cast<FormFields*>(api->shells->fields(cir[i]));
            if (w && w->phase < 3) {
                w->phase = 3;
                w->frame = fm::kCirRotStop;
                if (!marked) { w->shot_sound = 1; marked = true; }
            }
        }
        play_sound(pl, kBankStyle, kSoundCircleRelease);
        f->circle_released = 0;
        f->circle_push = 0.0f;
    }
}

dmc4_shell form_spawn(void* pl, uint8_t kind, int index, int count, const float pos[3]) {
    const dmc4_shell s = api->shells->spawn(g_form_cls, pl, pos, at<float>(pl, pf::kRotNow));
    auto* w = static_cast<FormFields*>(api->shells->fields(s));
    if (!w) return 0;
    w->player = pl;
    w->kind = kind;
    w->index = (uint8_t)index;
    w->count = (uint8_t)count;
    w->phase = 1;
    api->shells->set_model(s, fm::kModel);
    return s;
}

// createSSwordCircle / Gale / Assault / Rain (cSSwordCtrl::checkShot), then the gauge
void form_create(void* pl, uint8_t kind) {
    const float* p = &at<float>(pl, pf::kPos);
    const float yaw = at<float>(pl, pf::kRotNow);
    void* target = lock_unit(lock_target(pl, 1, 1));
    switch (kind) {
    case fm::kCircle:
        player_fx(pl, 0x3A);   // the summon on him
        play_sound(pl, kBankStyle, kSoundCircleMade);
        for (int i = 0; i < fm::kCirNum; ++i) {
            const dmc4_shell s = form_spawn(pl, kind, i, fm::kCirNum, p);
            if (auto* w = static_cast<FormFields*>(api->shells->fields(s))) {
                w->angle = yaw + 6.2831853f * i / fm::kCirNum;
                w->radius = fm::kCirRMin;
                w->frame = fm::kCirFrame;
                w->hits = fm::kCirHits;
                w->speed = fm::kCirSpeed;
            }
        }
        break;
    case fm::kGale: {
        float c[3];
        if (!target_center(target, c)) return;
        play_sound(pl, kBankStyle, kSoundGaleSpin, nullptr, -1, c);   // SE setPhase(1): the first sword, at the centre
        for (int i = 0; i < fm::kGaleNum; ++i) {
            const dmc4_shell s = form_spawn(pl, kind, i, fm::kGaleNum, c);
            shell_fx(s, 0x36, true);   // its aura
            if (auto* w = static_cast<FormFields*>(api->shells->fields(s))) {
                w->target = target;
                w->angle = 6.2831853f * i / fm::kGaleNum;
                w->radius = fm::kGaleRadius;
                w->speed = fm::kGaleRotSpeed;
                w->frame = fm::kGaleRotFrame;
            }
        }
        break;
    }
    case fm::kAssault:
        play_sound(pl, kBankStyle, kSoundAssaultMade);
        for (int i = 0; i < fm::kAsNum; ++i) {
            const dmc4_shell s = form_spawn(pl, kind, i, fm::kAsNum, p);
            if (auto* w = static_cast<FormFields*>(api->shells->fields(s))) {
                const float k = (float)(i / 2) / (fm::kAsNum / 2), side = (i & 1) ? -1.0f : 1.0f;   // pairs, mirrored
                for (int a = 0; a < 3; ++a) w->pos[a] = fm::kAsUp[a] + (fm::kAsDown[a] - fm::kAsUp[a]) * k;
                w->pos[0] *= side;
                w->target = target;
                w->frame = fm::kAsShotFrame;
                shell_fx(s, 0x3B, true);   // it appears
                shell_fx(s, 0x3C, true);   // its aura
            }
        }
        break;
    case fm::kRain: {
        float c[3];
        if (!target_center(target, c)) return;
        // createSSwordRain 0x4F6070: place 0 = the centre, then rings at 100 cm + SSwordRain_Range (60) each, at angles
        // 90 down to 0 in steps of 90 / 45 / 30 / 15, every point +-100 cm at random and mirrored into the other
        // quadrants (4 + 8 + 12 + 24 places). Only the first SSwordRain_AppNum (24 at level 2) places are used, in a
        // random order: the centre and the inner rings. Until 2026-12-05 ours had no centre and drew 24 of all 48 ring
        // places, so half fell 2.2-2.8 m out (the user: "it also occasionally misses").
        uint32_t seed = (uint32_t)api->frame_count() * 2654435761u ^ 0x5bd1e995u;
        if (!seed) seed = 7;
        float spots[49][2] = {};
        int n = 1;
        float step = 90.0f, rad = 100.0f;
        const float next_step[4] = {45.0f, 30.0f, 15.0f, 15.0f};
        for (int r = 0; r < 4; ++r) {
            const int count = (int)(90.0f / step);
            for (int j = 0; j <= count && n < 49; ++j) {
                const float a = (90.0f - step * j) * 0.0174533f;
                const float x = std::cos(a) * rad + (rnd_unit(seed) * 200.0f - 100.0f);
                const float z = std::sin(a) * rad + (rnd_unit(seed) * 200.0f - 100.0f);
                spots[n][0] = x; spots[n][1] = z; ++n;
                if (j != 0 && n < 49) { spots[n][0] = -x; spots[n][1] = z; ++n; }
                if (j != count && n < 49) { spots[n][0] = x; spots[n][1] = -z; ++n; }
                if (j != 0 && j != count && n < 49) { spots[n][0] = -x; spots[n][1] = -z; ++n; }
            }
            step = next_step[r];
            rad += fm::kRainRing;
        }
        const int used = fm::kRainNum < n ? fm::kRainNum : n;
        for (int i = 0; i < fm::kRainNum; ++i) {
            const int pick = i + (int)(rnd_next(seed) % (uint32_t)(used - i));   // a random unused place of the first
            std::swap(spots[i][0], spots[pick][0]);
            std::swap(spots[i][1], spots[pick][1]);
            const float pos[3] = {c[0] + spots[i][0], c[1] + fm::kRainHeight + fm::kRainSky, c[2] + spots[i][1]};
            const dmc4_shell s = form_spawn(pl, kind, i, fm::kRainNum, pos);
            if (auto* w = static_cast<FormFields*>(api->shells->fields(s))) {
                std::memcpy(w->pos, pos, 12);
                w->target = target;
                w->frame = 10.0f;   // phase 1: hidden 10 frames
                api->shells->show(s, 0);
                const float down[3] = {0.0f, -1.0f, 0.0f};
                api->shells->look_along(s, down);
            }
        }
        break;
    }
    }
    spend(pl);
    VergilFields* f = fields_of(pl);
    if (f && kind != fm::kCircle) f->circle_enable = 0;   // Gale / Assault / Rain clear mIsEnableCircle
    if (f && kind == fm::kCircle) f->circle_enable = 0;
}

// ---- the formation shells ----
void circle_place(dmc4_shell s, FormFields* w) {
    const float* p = &at<float>(w->player, pf::kPos);
    const float y = p[1] + fm::kCirHeight + std::sin(w->bob * 0.0174533f + w->index) * fm::kCirSwingH;
    const float pos[3] = {p[0] + std::sin(w->angle) * w->radius, y, p[2] + std::cos(w->angle) * w->radius};
    api->shells->set_pos(s, pos);
    // SE update 0x514460: setAngle(calcAngleX(centre, sword) x mRotationSpeed, mRotY, 0): the blade points out from him,
    // tilted along the line from the circle's centre (its bob) while it spins, level once the spin has stopped. Until
    // 2026-12-05 it pointed along its way round (the user: "tangential to the circle instead of facing outwards").
    const float spin = std::fmin(std::fmax(w->speed / fm::kCirSpeed, 0.0f), 1.0f);
    const float rise = y - (p[1] + fm::kCirHeight);
    const float pitch = std::atan2(rise, w->radius > 1.0f ? w->radius : 1.0f) * spin;
    const float out[3] = {std::sin(w->angle), std::tan(pitch), std::cos(w->angle)};
    api->shells->look_along(s, out);
}
void circle_update(dmc4_shell s, FormFields* w, float dt) {
    w->bob += fm::kCirSwingW * dt * 6.0f;
    switch (w->phase) {
    case 1:   // spread out, then spin; a new hit group each turn
        w->radius = fm::kCirRMax;
        w->phase = 2;
        w->dist = 0.0f;
        shell_fx(s, 0x17, true);   // its aura
        api->shells->set_collision(s, fm::kCirCol, fm::kCirAtk, 360.0f / fm::kCirSpeed, 1);
        [[fallthrough]];
    case 2:
        w->angle += w->speed * 0.0174533f * dt;
        w->dist += w->speed * dt;
        if (w->dist >= 360.0f) {
            w->dist -= 360.0f;
            api->shells->set_collision(s, fm::kCirCol, fm::kCirAtk, 360.0f / fm::kCirSpeed, 1);
        }
        circle_place(s, w);
        w->frame -= dt;
        if (w->frame <= 0.0f) {   // its time is up: it breaks (SE setPhase(8))
            shell_fx(s, 0x18, false);
            sound_where(s, kSoundCircleBreak);
            api->shells->end(s);
        }
        break;
    case 3:   // setPreShoot: the spin stops, a frame's wait
        w->speed = w->speed > 0.0f ? w->speed - fm::kCirSpeed / fm::kCirRotStop * dt : 0.0f;
        w->angle += (w->speed > 0.0f ? w->speed : 0.0f) * 0.0174533f * dt;
        circle_place(s, w);
        w->frame -= dt;
        if (w->frame <= -fm::kCirStopWait) { w->phase = 4; api->shells->clear_collision(s); }
        break;
    case 4:   // wait for the gun to go up, then each in its turn
        circle_place(s, w);
        if (!gun_held(w->player)) { w->phase = 5; w->frame = fm::kCirOrder[w->index % 8] * fm::kCirDelay; }
        break;
    case 5:
        circle_place(s, w);
        w->frame -= dt;
        if (w->frame <= 0.0f) { w->phase = 6; w->frame = fm::kCirPullFrame; w->timer = 0.0f; }
        break;
    case 6:   // pulled in
        w->radius -= fm::kCirPullSpeed * std::pow(fm::kCirPullRate, w->timer) * dt;
        w->timer += dt;
        circle_place(s, w);
        w->frame -= dt;
        if (w->frame <= 0.0f) {   // and shot out
            w->dir[0] = std::sin(w->angle); w->dir[1] = 0.0f; w->dir[2] = std::cos(w->angle);
            api->shells->look_along(s, w->dir);
            const float v[3] = {w->dir[0] * fm::kCirShotSpeed, 0.0f, w->dir[2] * fm::kCirShotSpeed};
            api->shells->set_velocity(s, v, 1);
            api->shells->set_collision(s, fm::kCirShotCol, fm::kCirShotAtk, 9999.0f, 0);
            shell_fx(s, 0x3D, true);   // the shot
            sound_following(s, kSoundFormShot);
            if (w->shot_sound) play_sound(w->player, kBankStyle, kSoundCircleShotHim);
            w->phase = 7;
            w->timer = 0.0f;
        }
        break;
    case 7:
        w->timer += dt;
        if (w->timer * fm::kCirShotSpeed > fm::kCirRange) { shell_fx(s, 0x10, false); api->shells->end(s); }
        break;
    }
}

void gale_update(dmc4_shell s, FormFields* w, float dt) {
    float c[3];
    if (w->phase < 3 && !target_center(w->target, c)) { api->shells->end(s); return; }
    if (w->phase < 3) std::memcpy(w->pos, c, 12);   // the centre it closes on
    switch (w->phase) {
    case 1:   // spin round the target until its time is up and the gun is released
        w->angle += w->speed * 0.0174533f * dt;
        w->speed *= std::pow(fm::kGaleRotRate, dt);
        w->frame -= dt;
        if (w->frame <= 0.0f && !gun_held(w->player)) {
            w->phase = 2;
            w->frame = fm::kGalePullFrame;
            w->timer = 0.0f;
            if (w->index == 0) play_sound(w->player, kBankStyle, kSoundGalePull, nullptr, -1, w->pos);   // SE setPhase(2)
        }
        break;
    case 2:   // pulled out
        w->radius += fm::kGalePullSpeed * std::pow(fm::kGalePullRate, w->timer) * dt;
        w->timer += dt;
        w->angle += w->speed * 0.0174533f * dt;
        w->frame -= dt;
        if (w->frame <= 0.0f) { w->phase = 3; w->timer = 0.0f; shell_fx(s, 0x37, true); }   // the trail
        break;
    case 3:   // fly in (index 0 waits at the centre until its groups go: it gets there in ~5 frames, ColFrame is 6)
        w->radius -= fm::kGaleFly * dt;
        if (w->index == 0 && w->radius < 0.0f) w->radius = 0.0f;
        w->timer += dt;
        if (w->index == 0 && !w->armed && w->timer >= fm::kGaleColFrame) {   // the blow ring + the core at the centre
            w->armed = 1;
            api->shells->set_pos(s, w->pos);
            shell_fx(s, 0x39, false);   // the hit at the centre
            api->shells->set_collision(s, fm::kGaleBlowCol, fm::kGaleBlowAtk, 30.0f, 1);
            api->shells->set_collision(s, fm::kGaleCoreCol, fm::kGaleCoreAtk, 3.0f, 1);
            w->phase = 4;
            w->frame = 30.0f;
            return;
        }
        if (w->index != 0 && (w->radius <= 0.0f || w->timer * fm::kGaleFly > fm::kGaleFlyLen)) {
            shell_fx(s, 0x38, false);   // it goes
            api->shells->end(s);
            return;
        }
        break;
    case 4:   // index 0: its groups run out
        w->frame -= dt;
        if (w->frame <= 0.0f) api->shells->end(s);
        return;
    }
    const float pos[3] = {w->pos[0] + std::sin(w->angle) * w->radius, w->pos[1], w->pos[2] + std::cos(w->angle) * w->radius};
    api->shells->set_pos(s, pos);
    const float in[3] = {-std::sin(w->angle), 0.0f, -std::cos(w->angle)};
    api->shells->look_along(s, in);
}

void assault_aim(dmc4_shell s, FormFields* w) {
    float pos[3], c[3], d[3];
    api->shells->get_pos(s, pos);
    if (target_center(w->target, c)) {
        d[0] = c[0] - pos[0]; d[1] = c[1] - pos[1]; d[2] = c[2] - pos[2];
    } else {
        const float yaw = at<float>(w->player, pf::kRotNow);
        d[0] = std::sin(yaw); d[1] = 0.0f; d[2] = std::cos(yaw);
    }
    const float n = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (n < 1e-3f) return;
    for (int k = 0; k < 3; ++k) w->dir[k] = d[k] / n;
    api->shells->look_along(s, w->dir);
}
void assault_update(dmc4_shell s, FormFields* w, float dt) {
    if (w->phase <= 3) {   // in its spot beside / behind him (his yaw), aiming
        const float* p = &at<float>(w->player, pf::kPos);
        const float yaw = at<float>(w->player, pf::kRotNow), c = std::cos(yaw), sn = std::sin(yaw);
        const float pos[3] = {p[0] + w->pos[0] * c + w->pos[2] * sn, p[1] + w->pos[1], p[2] - w->pos[0] * sn + w->pos[2] * c};
        api->shells->set_pos(s, pos);
        assault_aim(s, w);
    }
    switch (w->phase) {
    case 1:   // waits ShotFrame, and for the gun to go up
        w->frame -= dt;
        if (w->frame <= 0.0f && !gun_held(w->player)) { w->phase = 3; w->frame = w->index * fm::kAsInterval; }
        break;
    case 3:
        w->frame -= dt;
        if (w->frame <= 0.0f) { w->phase = 4; w->frame = fm::kAsPullFrame; w->timer = 0.0f; }
        break;
    case 4: {   // pulled back against its aim, then the shot
        float pos[3];
        api->shells->get_pos(s, pos);
        const float k = fm::kAsPullSpeed * std::pow(fm::kAsPullRate, w->timer) * dt;
        for (int a = 0; a < 3; ++a) pos[a] -= w->dir[a] * k;
        api->shells->set_pos(s, pos);
        w->timer += dt;
        w->frame -= dt;
        if (w->frame <= 0.0f) {
            const float v[3] = {w->dir[0] * fm::kAsSpeed, w->dir[1] * fm::kAsSpeed, w->dir[2] * fm::kAsSpeed};
            api->shells->set_velocity(s, v, 1);
            api->shells->set_collision(s, fm::kAsCol, fm::kAsAtk, 9999.0f, 1);   // level 2: it pierces
            shell_fx(s, 0x3D, true);   // the shot
            sound_following(s, kSoundFormShot);
            w->phase = 5;
            w->timer = 0.0f;
        }
        break;
    }
    case 5:
        w->timer += dt;
        if (w->timer * fm::kAsSpeed > fm::kAsRange) { shell_fx(s, 0x3E, false); api->shells->end(s); }
        break;
    }
}

void rain_update(dmc4_shell s, FormFields* w, float dt) {
    switch (w->phase) {
    case 1:   // hidden a moment
        w->frame -= dt;
        if (w->frame <= 0.0f) {   // shown, its aura
            w->phase = 2;
            api->shells->show(s, 1);
            shell_fx(s, 0x3F, true);
            if (w->index == 0) sound_where(s, kSoundRainShown);
        }
        break;
    case 2:   // shown, waiting for the gun to go up
        if (!gun_held(w->player)) { w->phase = 3; w->frame = w->index * fm::kRainDraw; }
        break;
    case 3:
        w->frame -= dt;
        if (w->frame <= 0.0f) { w->phase = 4; w->frame = fm::kRainPullFrame; }
        break;
    case 4: {   // rises, then falls
        float pos[3];
        api->shells->get_pos(s, pos);
        pos[1] += fm::kRainPullSpeed * dt;
        api->shells->set_pos(s, pos);
        w->frame -= dt;
        if (w->frame <= 0.0f) {
            const float v[3] = {0.0f, -fm::kRainFall, 0.0f};
            api->shells->set_velocity(s, v, 1);
            api->shells->set_collision(s, fm::kRainCol, fm::kRainAtk, 30.0f, 1);
            shell_fx(s, 0x40, true);   // the fall's trail
            sound_where(s, kSoundRainFall);
            w->phase = 5;
            w->timer = 0.0f;
        }
        break;
    }
    case 5:
        w->timer += dt;
        if (w->timer > 40.0f) api->shells->end(s);   // fell past everything
        break;
    case 6:   // in the ground
        w->frame -= dt;
        if (w->frame <= 0.0f) {   // SE kill: the break effect and 0x123
            shell_fx(s, 0x18, false);
            sound_where(s, kSoundBreak);
            api->shells->end(s);
        }
        break;
    }
}

void form_update(dmc4_shell s, void* fp, float dt) {
    auto* w = static_cast<FormFields*>(fp);
    switch (w->kind) {
    case fm::kCircle: circle_update(s, w, dt); break;
    case fm::kGale: gale_update(s, w, dt); break;
    case fm::kAssault: assault_update(s, w, dt); break;
    case fm::kRain: rain_update(s, w, dt); break;
    }
}
void form_hit(dmc4_shell s, void* fp, const dmc4_shell_hit* h) {
    auto* w = static_cast<FormFields*>(fp);
    switch (w->kind) {
    case fm::kCircle:   // each hit wears the circle down; the shot breaks on its first
        if (w->phase == 7) {
            shell_fx(s, 0x0F, false);
            sound_where(s, kSoundBreak);   // SE hitMessage in phase 7
            api->shells->end(s);
            break;
        }
        if (--w->hits <= 0) {
            shell_fx(s, 0x18, false);
            sound_where(s, kSoundCircleBreak);   // SE setPhase(8) through requestSSwordCircleBreakSe
            api->shells->end(s);
        }
        break;
    case fm::kAssault:   // SE hitMessage: 0x123 on every hit (it pierces on)
        sound_where(s, kSoundBreak);
        break;
    case fm::kRain: {   // uPlVergilShell_SSwordRain::hitMessage 0x516920 + updateHitPhase
        if (!h->victim || !api->game->in_moveline(h->victim, 15)) break;
        const uint32_t status = at<uint32_t>(h->victim, 0xEA8);   // uActor::mActorStatus: 1 ground, 2 air, 4 down
        if (status & 5) {   // SE: a grounded enemy (mLand or AS_GROUND) is pinned: the freeze entry (sdk/HitSlow)
            if (!w->pin) {
                w->pin = 1;
                api->shells->set_collision(s, fm::kRainCol, fm::kRainPinAtk, 2.0f, 1);
            }
        } else {
            // ours (the user, 2026-12-05: "should suspend enemies if they're in mid-air instead of pushing them down
            // for every hit"): SE gives an airborne enemy only the damage entry, whose slow timer 0 ends any freeze,
            // and its GROUND blown type slams it once its blown gauge fills. Here the hit keeps its damage but takes
            // its slow from the freeze entry (the group's mpAttackStatusSrc +0xFC, which HitSlow reads after this
            // callback), so every sword holds it in the air; it falls when the rain is over
            const uintptr_t g = (uintptr_t)h->own_group;
            const uintptr_t mgr = g ? at<uintptr_t>((void*)g, 0x98) : 0;
            const uintptr_t atk = mgr ? at<uintptr_t>((void*)mgr, 0x28C) : 0;
            if (atk && at<int>((void*)atk, 0x60) > fm::kRainPinAtk) {
                const uintptr_t e = reinterpret_cast<const uintptr_t*>(at<uintptr_t>((void*)atk, 0x64))[fm::kRainPinAtk];
                if (e) at<uintptr_t>((void*)g, 0xFC) = at<uintptr_t>((void*)e, 0x0C);
            }
        }
        break;
    }
    default:
        break;
    }
}
void form_wall(dmc4_shell s, void* fp, const float*, const float*) {
    auto* w = static_cast<FormFields*>(fp);
    if (w->kind == fm::kRain && w->phase == 5) {   // stuck in the ground
        shell_fx(s, 0x41, false);   // the ground hit
        api->shells->clear_collision(s);
        w->phase = 6;
        w->frame = fm::kRainGround;
        return;
    }
    shell_fx(s, w->kind == fm::kAssault ? 0x14 : 0x0F, false);   // it breaks on the stage
    api->shells->end(s);
}

// cSSwordCtrl::update: the cool-down, and back to the first spot after a pause
void ss_update(void* pl, VergilFields* f) {
    const float dt = delta(pl);
    if (f->ss_interval > 0.0f) f->ss_interval -= dt;
    f->ss_idle += dt;
    if (f->ss_idle >= ss::kIdleReset) f->ss_index = ss::kFirstIndex;
    form_inputs(pl, f);
}

// cSSwordCtrl::checkShot: a reserved shot once the cool-down is over
void ss_check_shot(void* pl, VergilFields* f) {
    if (f->form_reserve && g_form_cls >= 0) {
        const uint8_t kind = f->form_reserve;
        f->form_reserve = 0;
        form_create(pl, kind);
    }
    if (!f->ss_reserve || f->ss_interval > 0.0f || g_sword_cls < 0) return;
    f->ss_reserve = 0;
    const int i = f->ss_index <= 6 ? f->ss_index : ss::kFirstIndex;
    float pos[3];
    ss_spot(pl, i, pos);
    const dmc4_shell s = api->shells->spawn(g_sword_cls, pl, pos, at<float>(pl, pf::kRotNow));
    if (s) {
        auto* w = static_cast<SwordFields*>(api->shells->fields(s));
        w->player = pl;
        w->index = (uint8_t)i;
        w->phase = 1;
        w->frame = ss::kShotFrame;
        api->shells->set_model(s, ss::kModel);
        sword_aim(s, w);
        shell_fx(s, 0x11, true);   // its aura (kept)
        shell_fx(s, 0x0D, true);   // it appears
        play_sound(pl, kBankStyle, kSoundAppear, nullptr, -1, pos);   // SE setPhase(PHASE_WAIT), where it appears
    }
    f->ss_index = (uint8_t)((i + 1) % 6);
    f->ss_interval = ss::kInterval[ss::kLv];
    f->ss_idle = 0.0f;
    // setPoseHold(SSword_PoseFrame), not during an attack (checkShot): his override (0x4E5B10) only on the ground, with
    // a lock-on turn of 0.419 rad a tick, then uPlayer's (0x9A0870): the gun pose (mPose.stat +0x16D0 = POSE_ST_GUN) held
    // that long (holdTimer +0x16D4): his lock-on stance plays while he shoots
    if (at<int>(pl, pf::kAction) != 12 && at<float>(pl, pf::kVelY) <= 0.0f && api->players->is_land(pl)) {
        float yaw;
        if (lockon_yaw(pl, &yaw)) rotate_request(pl, yaw, trick::kTurnLockOn);
        at<uint32_t>(pl, 0x16D0) = 1;
        at<float>(pl, 0x16D4) = ss::kPoseFrame;
    }
}
