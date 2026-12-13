// dmc5.cpp: DMC5 Vergil's moves in the port (the user, 2026-12-13): Void Slash and Aerial Cleave. Their motions are
// DMC5's retargeted onto pl030 (motion\pl030\pl030_dmc5.lmt, Albam's scripts/dmc5_retarget.py), their rows and stages
// MoveDef files (nativePC\movedef\vergil_dmc5_*.xml), their hits pl030.atk / .col / .idx entries
// (tools/add_dmc5_hits.py). Everything from DMC5's own data: the clips' tracks (tools/dmc5_clips.py) and request sets
// (tools/dmc5_rcol.py). Here: what MoveDef doesn't do. Notes: E:\DMC mod stuffs\Vibed\Vergil\dmc5_moves.md.
//
// - Their motions sit in whatever bank the motion registry picked, so the motion-keyed tables (SE's Judgement Cut
//   windows, the motion effects) key them by attack id instead (dmc5_motion_key).
// - Judgement Cut windows from DMC5's PL track: JudgeMentCutJR = the just release, JudgeMentCut = a release allowed,
//   JudgeMentCutCharge = charging allowed.
// - Motion effects: SE's of the closest moves (Upper Slash's trail for the cut, air combo B's slashes for the hover
//   and the dive, Helm Breaker's landing for the slam, the sheathe glints), at DMC5's frames.
// - Void Slash's rift (DMC5's shell YMT_ScrapeSlash_Finish, spawned at frame 42): a shell 250 cm ahead that, 119 frames
//   later (the sheathe, frame 161), collapses: one hit with DMC5's suction values (pl030Shl entry 51: 200 damage, no
//   reaction, its slow timer 0 ends the cut's time stop) and a few light pulses (52). Each enemy they reach takes a step
//   toward a point in front of him: at most 1 m, at 12 cm a frame, then it stops (the user: "like a step towards
//   Vergil, not a vacuum"). It moves the way dmc4_hook's CustomProjectile black hole moves enemies (its velocity, set
//   through API 25 actor_velocity, with a hit that has no reaction; the user: "reference that", and "shouldn't use
//   knockback for void slash").
#include "vergil.hpp"

#include <algorithm>
#include <cmath>

namespace dmc5 {
namespace {

constexpr uint32_t kIdVoidSlash = 90, kIdCleave = 91, kIdCleaveDive = 0x8A, kIdCleaveLand = 0x8B;
constexpr uint32_t kKeyBase = 0xD000;   // past any bank << 8 | block (banks 0-15)
constexpr uint32_t key_of(uint32_t attack_id) { return kKeyBase | attack_id; }

// the rift (DMC5 YMT_ScrapeSlash_Finish; frames from the clip: spawned at 42, the sheathe at 161)
constexpr float kRiftSpawnFrame = 42.0f;
constexpr float kRiftCollapseFrame = 161.0f;    // the sheathe: Void Slash's frame that collapses it (dmc5_update)
constexpr float kRiftCollapseAge = 119.0f;      // ... or this many of its own frames (161 - 42), if he left the move
// DMC5's area sets centre about 2.5 m ahead. Albam's rift effect (scripts/dmc5_effects.py WHIRL) centres its whirl on
// him from this: 258 cm back from the shell (he's ~1.2-1.3 m behind his frame-42 spot by then). Moving the shell
// moves the whirl off him: change WHIRL with it (the user, 2026-12-13: the whirl centred on Vergil, matching the slash)
constexpr float kRiftAhead = 250.0f, kRiftHeight = 100.0f;
constexpr float kPullAhead = 120.0f;            // where the pull aims: in front of him (DMC5's suction shapes)
// the pull is a step toward him, not a vacuum (the user, 2026-12-13: "like a step towards Vergil"; 1 m was "maybe too
// slight, let them slide a bit"): each enemy the collapse reaches slides at most kStepLength toward the point (never
// within kPullReach of it), fast at first and easing out to rest: kSlideShare of what's left each frame, at most
// kSlideMax cm, until within kSlideRest cm (the first slide kept 4 cm a frame to the end and stopped dead there, which
// "feels a bit artificial": the user, 2026-12-13), once per rift
constexpr float kStepLength = 180.0f;
constexpr float kSlideShare = 0.15f, kSlideMax = 28.0f, kSlideRest = 0.5f;
constexpr float kPullReach = 40.0f;
constexpr float kPulseEvery = 5.0f;             // CustomProjectile's re-hit interval: late arrivals get their step
constexpr int kPulses = 4;                      // after the collapse hit
constexpr float kHitLife = 3.0f;
constexpr int kMaxPulled = 8;
constexpr float kRiftFailsafe = 300.0f;
constexpr int kRiftGroup = 14;                  // pl030Shl: Round Trip's 5 m pull sphere
constexpr int kCollapseAtk = 51;                // pl030Shl DMC5-VS-pull (add_dmc5_hits.py SHELL_HITS)
constexpr int kPulseAtk = 52;                   // pl030Shl DMC5-VS-pulse: 10 damage, no reaction
// DMC5's own effects rebuilt as DX9 .efl (Albam's scripts/dmc5_effects.py from efd_03_pl0800_003_01 / _003_03 /
// _003_02, node group 人_新技_集中2; DMC5's attach offset and level-2 scale baked in): the rift from its opening, the
// collapse at the sheathe (both centred on the shell), the ground impact on the floor 2 m ahead of him
constexpr const char* kEflRift = "effect\\efl\\pl030\\dmc5_voidslash_rift";
constexpr const char* kEflCollapse = "effect\\efl\\pl030\\dmc5_voidslash_collapse";
constexpr const char* kEflGround = "effect\\efl\\pl030\\dmc5_voidslash_ground";
constexpr float kGroundAhead = 200.0f;
// the collapse's sound, style bank, at the shell: the Judgement Cut's strong cut (cut.cpp's 0xEB), alone. The sheathe
// itself is the LMT's (msse 388 into sheath_fin_strong at frame 162). Tried and dropped (the user, 2026-12-13: "the
// sfx of the collapse is very off, it's mistimed and there may be some doubling"): JCE's ms_zettou_finish (request 425)
// carries a 1000 ms delay in its request (timed for JCE), and the ring ms_wp002_kiiiiin (219) layered on the cut
constexpr int kSoundCollapse = 0xEB;
// the glass shatter (the user: "also not the shattering sound that I know"): Judgement Cut End's finishing shatter
// ms_zettou_finish (style request 425), whose request delays it 1000 ms (no other request plays its sample, program 131
// key 15): requested 60 game frames ahead of the collapse, in Void Slash's own frames (x the motion's frame step, so it
// lands on the collapse at any game speed), at the rift
constexpr int kSoundShatter = 425;
constexpr float kShatterLeadFrames = 60.0f;

struct Pulled {
    void* actor;
    float step_to[3];   // where its step ends
    uint8_t moving;     // 0 = its step is done (it stays listed: one step per rift)
    uint8_t pad[3];
};
struct RiftFields {
    float age;
    float pulse_timer;
    float target[3];
    Pulled pulled[kMaxPulled];   // what its hits reached: steered every tick, stopped at the step's end and its end
    void* rift_effect;           // its opening effect (the shell holds it until it ends): ended at the collapse
    uint8_t collapsed;
    uint8_t pulses_left;
    uint8_t shown;
    uint8_t collapse_now;   // set by dmc5_update when Void Slash reaches its sheathe
};
int g_rift_cls = -1;

void pulse(dmc4_shell shell, int atk_entry) {
    api->shells->set_collision(shell, kRiftGroup, atk_entry, kHitLife, 1);
}

// the ground impact: on the floor 2 m ahead of him (his feet's height), turned with him
void ground_impact(void* player) {
    const float yaw = at<float>(player, pf::kRotNow);
    const float ahead[3] = {0.0f, 0.0f, kGroundAhead};
    float position[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    offset_by_yaw(unit_pos(player), yaw, ahead, position);
    const float turn[4] = {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
    api->game->effect(kEflGround, player, kEffectLine, fx_group(player, 0), api->game->ground_material(player), 1,
                      position, turn);
}

// The velocity toward its step's end (CustomProjectile's black hole moves enemies the same way: their mVel, with a hit
// that has no reaction). Nothing resets it, so the rift steers it every tick and stops it at the step's end (else it
// slid on for good, off the arena: 2026-12-13). false = the step is done (stopped)
bool steer(Pulled& pulled) {
    const float stop[3] = {0.0f, 0.0f, 0.0f};
    if (!alive_enemy(pulled.actor)) {
        pulled.moving = 0;
        return false;
    }
    const float* actor_pos = unit_pos(pulled.actor);
    const float offset[3] = {pulled.step_to[0] - actor_pos[0], 0.0f, pulled.step_to[2] - actor_pos[2]};
    const float distance = length3(offset);
    if (distance < kSlideRest) {
        api->game->actor_velocity(pulled.actor, stop, nullptr);
        pulled.moving = 0;
        return false;
    }
    const float speed = std::min(distance * kSlideShare, kSlideMax);
    const float velocity[3] = {speed * offset[0] / distance, 0.0f, speed * offset[2] / distance};
    api->game->actor_velocity(pulled.actor, velocity, nullptr);
    return true;
}

void release_all(RiftFields* rift) {
    const float stop[3] = {0.0f, 0.0f, 0.0f};
    for (Pulled& pulled : rift->pulled) {
        if (pulled.actor && pulled.moving && alive_enemy(pulled.actor)) api->game->actor_velocity(pulled.actor, stop, nullptr);
        pulled = Pulled{};
    }
}

void steer_all(RiftFields* rift) {
    for (Pulled& pulled : rift->pulled)
        if (pulled.actor && pulled.moving) steer(pulled);
}

void rift_update(dmc4_shell shell, void* shell_fields, float dt) {
    auto* rift = static_cast<RiftFields*>(shell_fields);
    void* player = api->shells->owner(shell);
    if (!rift->shown) {
        rift->shown = 1;
        rift->rift_effect = api->shells->effect(shell, kEflRift, 1, player ? fx_group(player, 0) : 0);   // sound: the cut's
    }
    rift->age += dt;
    if (rift->age > kRiftFailsafe || !player) {
        release_all(rift);
        api->shells->end(shell);
        return;
    }
    if (!rift->collapsed) {
        if (!rift->collapse_now && rift->age < kRiftCollapseAge) return;
        rift->collapsed = 1;
        const float yaw = at<float>(player, pf::kRotNow);
        const float ahead[3] = {0.0f, 0.0f, kPullAhead};
        offset_by_yaw(unit_pos(player), yaw, ahead, rift->target);
        // the rift's own effect fades out as the collapse starts (the user, 2026-12-13: "the slash effect should also
        // completely fade away when collapse start, they overlap right now": its lingering parts run ~110-125 frames,
        // and the move reaches the sheathe sooner at higher game speed)
        if (rift->rift_effect) api->game->effect_end(rift->rift_effect);
        rift->rift_effect = nullptr;
        api->shells->effect(shell, kEflCollapse, 0, fx_group(player, 0));
        ground_impact(player);
        shell_sound_here(shell, player, kSoundCollapse);
        pulse(shell, kCollapseAtk);
        rift->pulses_left = kPulses;
        rift->pulse_timer = kPulseEvery;
        return;
    }
    steer_all(rift);
    rift->pulse_timer -= dt;
    if (rift->pulse_timer > 0.0f) return;
    if (rift->pulses_left == 0) {
        release_all(rift);
        api->shells->end(shell);
        return;
    }
    --rift->pulses_left;
    rift->pulse_timer = kPulseEvery;
    pulse(shell, kPulseAtk);
}

// a hit gives the struck enemy its step toward the point (once per rift): kStepLength, horizontal, never within
// kPullReach of the point
void rift_hit(dmc4_shell, void* shell_fields, const dmc4_shell_hit* hit) {
    auto* rift = static_cast<RiftFields*>(shell_fields);
    if (!hit || !hit->victim || !rift->collapsed || !alive_enemy(hit->victim)) return;
    Pulled* free_slot = nullptr;
    for (Pulled& pulled : rift->pulled) {
        if (pulled.actor == hit->victim) return;
        if (!pulled.actor && !free_slot) free_slot = &pulled;
    }
    if (!free_slot) return;
    const float* actor_pos = unit_pos(hit->victim);
    const float offset[3] = {rift->target[0] - actor_pos[0], 0.0f, rift->target[2] - actor_pos[2]};
    const float distance = length3(offset);
    const float step = std::min(kStepLength, distance - kPullReach);
    free_slot->actor = hit->victim;
    free_slot->moving = step > 1.0f ? 1 : 0;
    for (int axis = 0; axis < 3; ++axis)
        free_slot->step_to[axis] = actor_pos[axis] + (distance > 0.0f && step > 0.0f ? offset[axis] / distance * step : 0.0f);
    if (free_slot->moving) steer(*free_slot);
}

// it goes away (its end, a room change, its owner gone): nothing it pulled keeps sliding
void rift_destroy(dmc4_shell, void* shell_fields) {
    release_all(static_cast<RiftFields*>(shell_fields));
}

void spawn_rift(void* player) {
    const float yaw = at<float>(player, pf::kRotNow);
    const float ahead[3] = {0.0f, kRiftHeight, kRiftAhead};
    float position[3];
    offset_by_yaw(unit_pos(player), yaw, ahead, position);
    api->shells->spawn(g_rift_cls, player, position, yaw);
}

} // namespace
} // namespace dmc5

using namespace dmc5;

// Judgement Cut windows (bit 0x18 just: work = frames a release still counts after the just frame; 0x19 release; 0x1A
// charge), DMC5's PL track: Void Slash JR 54-61 / 161-168, JC 62-160 / 169-210, charge 0-210; the Cleave's landing
// JR 30-36 / 83-90, JC 36-83 / 91-144, charge 0-144; its dive charges (2-10, the loop's length). The release windows
// start right after each just frame, as SE's do (ds_charge takes a release only inside 0x19 or on the just frame's
// tick; a release in DMC5's JR range still counts as just through the work frames): starting them at DMC5's
// JudgeMentCut keys left 55-61 dead, and no JDC came out (2026-12-13).
extern const SeWindow kDmc5Windows[] = {
    {(uint16_t)key_of(kIdVoidSlash), 0x18, 7, 54, 55},   {(uint16_t)key_of(kIdVoidSlash), 0x18, 7, 161, 162},
    {(uint16_t)key_of(kIdVoidSlash), 0x19, 0, 55, 161},  {(uint16_t)key_of(kIdVoidSlash), 0x19, 0, 162, 211},
    {(uint16_t)key_of(kIdVoidSlash), 0x1A, 0, 0, 211},
    {(uint16_t)key_of(kIdCleaveLand), 0x18, 6, 30, 31},  {(uint16_t)key_of(kIdCleaveLand), 0x18, 7, 83, 84},
    {(uint16_t)key_of(kIdCleaveLand), 0x19, 0, 31, 83},  {(uint16_t)key_of(kIdCleaveLand), 0x19, 0, 84, 145},
    {(uint16_t)key_of(kIdCleaveLand), 0x1A, 0, 0, 145},
    {(uint16_t)key_of(kIdCleaveDive), 0x1A, 0, 0, 999},
};
extern const int kDmc5WindowCount = (int)(sizeof kDmc5Windows / sizeof kDmc5Windows[0]);

// motion effects (rMotionEffect works, effects.cpp's elements): SE Upper Slash's trail (700) and Rapid Slash's end
// slashes (802 / 803) for the cut, Helm Breaker's landing (2400 / 2402) with air combo B's slashes (500 / 501) for the
// slam (the user: no slashes in the hover or the dive, only on the landing), and every Yamato sheathe's glints
// (2, 6000)
extern const Dmc5FxTrigger kDmc5Fx[] = {
    {(uint16_t)key_of(kIdVoidSlash), 41, 700},  {(uint16_t)key_of(kIdVoidSlash), 41, 802},
    {(uint16_t)key_of(kIdVoidSlash), 41, 803},  {(uint16_t)key_of(kIdVoidSlash), 160, 2},
    {(uint16_t)key_of(kIdVoidSlash), 160, 6000},
    {(uint16_t)key_of(kIdCleaveLand), 1, 2400}, {(uint16_t)key_of(kIdCleaveLand), 1, 2402},
    {(uint16_t)key_of(kIdCleaveLand), 1, 500},  {(uint16_t)key_of(kIdCleaveLand), 1, 501},
    {(uint16_t)key_of(kIdCleaveLand), 80, 2},   {(uint16_t)key_of(kIdCleaveLand), 80, 6000},
};
extern const int kDmc5FxCount = (int)(sizeof kDmc5Fx / sizeof kDmc5Fx[0]);

// the key the motion-keyed tables use: a DMC5 move's attack id while he plays it, else his motion
uint32_t dmc5_motion_key(void* pl) {
    if (at<uint32_t>(pl, pf::kAction) == (uint32_t)kActAttack) {
        const uint32_t attack_id = at<uint32_t>(pl, pf::kAtckId);
        if (attack_id == kIdVoidSlash || attack_id == kIdCleave || attack_id == kIdCleaveDive || attack_id == kIdCleaveLand)
            return key_of(attack_id);
    }
    return motion_word(pl);
}

// each tick: Void Slash's rift at frame 42
void dmc5_update(void* pl, VergilFields* f) {
    const float now = frame(pl);
    if (dmc5_motion_key(pl) != key_of(kIdVoidSlash)) {
        f->dmc5_prev_frame = -1.0f;
        return;
    }
    if (now < f->dmc5_prev_frame) f->dmc5_prev_frame = -1.0f;   // the motion started over
    if (f->dmc5_prev_frame < kRiftSpawnFrame && now >= kRiftSpawnFrame) spawn_rift(pl);
    const float shatter_frame = kRiftCollapseFrame - kShatterLeadFrames * delta(pl);
    if (f->dmc5_prev_frame < shatter_frame && now >= shatter_frame) {   // the shatter, early by its request's delay
        dmc4_shell rifts[8];
        const int count = api->shells->list(g_rift_cls, pl, rifts, 8);
        if (count > 0) shell_sound_here(rifts[0], pl, kSoundShatter);
    }
    if (f->dmc5_prev_frame < kRiftCollapseFrame && now >= kRiftCollapseFrame) {   // the sheathe: his rifts collapse
        dmc4_shell rifts[8];
        const int count = api->shells->list(g_rift_cls, pl, rifts, 8);
        for (int index = 0; index < count; ++index)
            if (auto* rift = static_cast<RiftFields*>(api->shells->fields(rifts[index]))) rift->collapse_now = 1;
    }
    f->dmc5_prev_frame = now;
}

void register_dmc5() {
    dmc4_shell_class rift = {};
    rift.size = sizeof rift;
    rift.name = "VoidSlashRift";
    rift.fields_size = sizeof(RiftFields);
    rift.update = rift_update;
    rift.hit = rift_hit;
    rift.destroy = rift_destroy;
    g_rift_cls = api->shells->register_class(self, &rift);
    if (g_rift_cls < 0) api->log(self, DMC4_LOG_ERROR, "Void Slash's rift shell class didn't register");
}
