// effects.cpp: his SE effects (list 0x39, Albam's DX9 conversions).
#include "vergil.hpp"

// the Judgement Cut's look (the plugin's setting "jdc_effect", the user 2026-12-05): 0 = SE's (ec130_06v1-3), 1 = the
// DanteJdc mod's (DX9 effect list 2 #0x8E, effect ec002_00v0, which that mod replaces)
int g_jdc_effect = 0;

// ---- his effects: SE list 0x39 (Albam's DX9 conversions of his SE .efl) ----
static const char* const kEfl39[] = {
#include "se_efl39.inc"
};
constexpr int kEfl39Count = (int)(sizeof kEfl39 / sizeof kEfl39[0]);
// uPlayerVergil::getEffectGroupFlag 0x4EDBA0: 1 << (charge 0 / 10 / 20 + Concentration 0-2 + DT 3), plus bit 31 for the
// normal costume. Concentration is dropped (the user, 2026-12-06: callers keep their level-2 constants); DT shifts every
// variant 3 bits up (fx_group).
constexpr uint32_t kFxGroup = 0x80000001u;
// the group a player's effect plays: `g` (0 = the base variant), its DT variant while his DT effects are on (SE: the
// form shown, mDevilType, or mDevilEffectFix): bits 0-28 move 3 up, the costume bits 29-31 stay
uint32_t fx_group(void* pl, uint32_t g) {
    if (!g) g = kFxGroup;
    const VergilFields* f = pl ? fields_of(pl) : nullptr;
    if (!f || !(f->dt_type || f->dt_effect_fix)) return g;
    return ((g & 0x1FFFFFFFu) << 3 & 0x1FFFFFFFu) | (g & 0xE0000000u);
}
// SE setEffectConst (following) / setEffectStayDir (placed) on a shell
void shell_fx(dmc4_shell s, int id, bool follow, uint32_t group) {
    if (id >= 0 && id < kEfl39Count && api->shells->effect)
        api->shells->effect(s, kEfl39[id], follow ? 1 : 0, fx_group(api->shells->owner(s), group));
}
// one following a player (createSSwordCircle's summon on him)
void player_fx(void* pl, int id) {
    if (id >= 0 && id < kEfl39Count) api->game->effect(kEfl39[id], pl, 0x14, fx_group(pl, 0), 0xFFFFFFFF, 0, nullptr, nullptr);
}

// one on a joint of his (SE setEffectConst / setEffectStayQuat at a joint); id >= 0 registers it (EFCT_TYPE_ERASE_RESET)
// so player_fx_end can finish it
void player_fx_joint(void* pl, int index, int joint, int id) {
    if (index < 0 || index >= kEfl39Count) return;
    void* fx = api->game->effect_joint(kEfl39[index], pl, joint, nullptr, nullptr, fx_group(pl, 0), 0xFFFFFFFFu);
    if (fx && id >= 0) api->game->register_effect(fx, pl, 1, id);
}
void player_fx_end(void* pl, int id) { api->game->finish_effect(pl, id); }
// one following him as player_fx, registered under id (EFCT_TYPE_ERASE_RESET: an action change erases it) so that
// player_fx_kill / player_fx_end can end it (SE setEffectConst with an id, e.g. Starfall's dive glow, id 12)
void player_fx_reg(void* pl, int index, int id, bool ground, uint32_t group) {
    if (index < 0 || index >= kEfl39Count) return;
    const uint32_t material = ground ? api->game->ground_material(pl) : 0xFFFFFFFFu;
    void* fx = api->game->effect(kEfl39[index], pl, 0x14, fx_group(pl, group), material, 0, nullptr, nullptr);
    if (fx && id >= 0) api->game->register_effect(fx, pl, 1, id);
}
void player_fx_kill(void* pl, int id) { api->game->kill_effect(pl, id); }
// one placed (SE setEffectStayQuat), registered on him under id (erased with id's kill)
void player_fx_stay(void* pl, int index, const float* pos3, const float* quat4, int id, uint32_t group) {
    if (index < 0 || index >= kEfl39Count) return;
    const float pos[4] = {pos3[0], pos3[1], pos3[2], 0.0f};
    void* fx = api->game->effect(kEfl39[index], pl, 0x14, fx_group(pl, group), 0xFFFFFFFF, 1, pos, quat4);
    if (fx && id >= 0) api->game->register_effect(fx, pl, 1, id);
}
// one following a model of his (SE setEffectConst on a weapon), registered on him under id (-1: not)
void model_fx(void* pl, void* model, int index, int id, uint32_t group) {
    if (!model || index < 0 || index >= kEfl39Count) return;
    void* fx = api->game->effect(kEfl39[index], model, 0x14, fx_group(pl, group), 0xFFFFFFFF, 0, nullptr, nullptr);
    if (fx && id >= 0) api->game->register_effect(fx, pl, 1, id);
}
// one following another unit (SE setEffectConst on an enemy)
void unit_fx(void* unit, int index, uint32_t group) {
    if (unit && index >= 0 && index < kEfl39Count)
        api->game->effect(kEfl39[index], unit, 0x14, group ? group : kFxGroup, 0xFFFFFFFF, 0, nullptr, nullptr);
}

// ---- motion effects (SE uMotionEffect, effect\mef\pl030): his slash trails and other per-motion effects ----
// uMotionEffect::move 0x4AE750: every SE LMT event group 3 bit that turns on (all of them as a motion starts) spawns the
// rMotionEffect element whose mWork is that bit's work value. DX9 LMTs carry no group 3, so the triggers are a table
// (src/se_fx.inc, tools/make_se_fx.py from Albam's convert_se_events.json) and the elements another (src/se_mef.inc,
// tools/make_se_mef.py from Vibed/RE/se_mef_pl030.json). A following element (mConst) rides its target's bone
// (uEffect::setParam -> DX9 uEffectVFR::setParamConst through api->game->effect_joint); a placed one goes to the target's
// position, its offset and turn by his yaw. Turns are degrees (+- the random range); mMaterial = the ground's material.
struct MefElement {
    uint16_t work;
    const char* path;
    float ofs[3], rot[3], rnd[3];
    uint8_t konst, bone, target, ground, material;
};
static const MefElement kMef[] = {
#include "se_mef.inc"
};
struct FxTrigger {
    uint16_t motion, frame;
    uint8_t bit;
    uint16_t work;
};
static const FxTrigger kFxTriggers[] = {
#include "se_fx.inc"
};

static const MefElement* mef_element(uint16_t work) {
    for (const MefElement& e : kMef)
        if (e.work == work) return &e;
    return nullptr;
}

// Euler degrees -> quaternion (x y z w), X then Y then Z
static void euler_quat(const float deg[3], float q[4]) {
    const float k = 0.0087266463f;   // degrees / 2 in radians
    const float cx = std::cos(deg[0] * k), sx = std::sin(deg[0] * k), cy = std::cos(deg[1] * k), sy = std::sin(deg[1] * k),
                cz = std::cos(deg[2] * k), sz = std::sin(deg[2] * k);
    q[0] = sx * cy * cz - cx * sy * sz;
    q[1] = cx * sy * cz + sx * cy * sz;
    q[2] = cx * cy * sz - sx * sy * cz;
    q[3] = cx * cy * cz + sx * sy * sz;
}
static void quat_mul(const float a[4], const float b[4], float out[4]) {   // a then b... as a * b
    out[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    out[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    out[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    out[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}

static void mef_spawn(void* pl, const MefElement& e, uint32_t& seed) {
    void* target = pl;
    if (e.target == 0x0A || e.target == 0x0B) target = api->players->own_weapon_model(pl, 0);   // the held Yamato
    else if (e.target == 0x14 || e.target == 0x15) return;   // the long weapon (summoned swords): no model
    if (!target) return;
    float deg[3];
    for (int k = 0; k < 3; ++k) deg[k] = e.rot[k] + (e.rnd[k] ? (rnd_unit(seed) * 2.0f - 1.0f) * e.rnd[k] : 0.0f);
    float q[4];
    euler_quat(deg, q);
    const uint32_t material = e.material ? api->game->ground_material(pl) : 0xFFFFFFFFu;
    if (e.konst) {
        api->game->effect_joint(e.path, target, e.bone, e.ofs, q, fx_group(pl, 0), material);
        return;
    }
    // placed: the target's position, the offset turned by his yaw
    const float* p = &at<float>(target, pf::kPos);
    const float yaw = at<float>(pl, pf::kRotNow), c = std::cos(yaw), s = std::sin(yaw);
    float pos[4] = {p[0] + e.ofs[0] * c + e.ofs[2] * s, p[1] + (e.ground ? 0.0f : e.ofs[1]), p[2] - e.ofs[0] * s + e.ofs[2] * c, 0.0f};
    const float qy[4] = {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
    float rot[4];
    quat_mul(qy, q, rot);
    api->game->effect(e.path, pl, 0x14, fx_group(pl, 0), material, 1, pos, rot);
}

void motion_effects_update(void* pl, VergilFields* f) {
    if (api->version < 15) return;
    const uint32_t m = motion_word(pl);
    const float fr = frame(pl);
    const bool fresh = m != f->fx_motion || fr < f->fx_frame;   // a new motion, or it started over
    const float from = fresh ? -1.0f : f->fx_frame;
    f->fx_motion = (uint16_t)m;
    f->fx_frame = fr;
    uint32_t seed = (uint32_t)api->frame_count() * 2654435761u ^ m * 40503u;
    if (!seed) seed = 11;
    for (const FxTrigger& t : kFxTriggers) {
        if (t.motion != m) continue;
        if ((float)t.frame <= from || (float)t.frame > fr) continue;
        if (const MefElement* e = mef_element(t.work)) mef_spawn(pl, *e, seed);
    }
}

// ---- the Judgement Cut charge glow and its perfect-timing cue (SE uPlayerVergil::updateDSlashChargeEffect 0x4EE2B0) ----
// From cDSlashCtrl (ds_update): once melee has charged DSlash_EffectTameFrame (5) frames, a glow on the sheath (list 0x39
// #0 ec130_06v0, createDSlashChargeEffect: on uPlWpVergilYamato::mpSheath, player effect id 7). When the just window
// opens (mJustTime > 0: the motion's just frame reached while charging, or the 90-frame charge loop's), the glow goes and
// the cue comes: a flash on him (#1 ec130_06v6, at joint 151) and the charged glow on the sheath (#5 ec130_06v4, id 8).
// A just-release cut fired before the cue (attack 17 / 23) still flashes. All of it goes when the charge ends
// (resetDSlashChargeEffect: ids 7-10). Group and material masks: all, as SE's calls. Sounds (style bank, on his joint
// 151 as SE's): the charge loop 0x104 with the glow; at the cue the loop stops and 0x105 + 0x106 play; the reset stops
// 0x104 and 0x106. Not yet: the DT versions (#0x5C / #0x5D on him, ids 9 / 10) and the hiding rules (V6).
// SE puts the glow (#0) and the flash (#1) on his joint 151, where the sheath hangs at his hip; here the sheath is often
// in his left hand (joint 153, bit 13: his idle, his attacks), so they hung at his hip (the user, 2026-12-05). With the
// sheath in his hand they play copies on 153 (tools/make_sheath_fx.py: ec130_06v0_hand / ec130_06v6_hand; the sheath
// sits on its joint with no offset, so the offsets fit), and the glow is spawned again when the sheath changes joints.
// (A record's joint is looked up on him even when the effect hangs on the sheath model: #5, authored on joint 0 for the
// sheath, is the one that works there.) The flash has an id (11, ours) so the charge's reset ends it, as SE's
// EFCT_TYPE_ERASE_RESET.
constexpr int kIdFlash = 11;
constexpr int kSoundCutChargeLoop = 0x104, kSoundCutCue = 0x105, kSoundCutCharged = 0x106;   // SE 0x4EE2B0 / 0x4EDCC0
constexpr int kSheathJoint = 151;
static void ds_cue_sounds(void* pl) {
    play_sound(pl, kBankStyle, kSoundCutCue, nullptr, kSheathJoint);
    play_loop_sound(pl, kBankStyle, kSoundCutCharged, nullptr, kSheathJoint);   // the reset stops it
}
static bool sheath_in_hand(void* pl) { return api->players->motion_seq(pl, 0, 13, 1) != 0; }
static void ds_fx_on_him(void* pl, int index, int id, bool hand) {
    const char* path = kEfl39[index];
    if (hand && index == 0) path = "effect\\efl\\pl030\\ec130_06v0_hand";
    if (hand && index == 1) path = "effect\\efl\\pl030\\ec130_06v6_hand";
    void* fx = api->game->effect_joint(path, pl, -1, nullptr, nullptr, 0xFFFFFFFFu, 0xFFFFFFFFu);
    if (fx) api->game->register_effect(fx, pl, 1, id);   // EFCT_TYPE_ERASE_RESET
}
static void ds_fx_glow(void* pl, VergilFields* f) {
    f->ds_fx_hand = sheath_in_hand(pl) ? 1 : 0;
    ds_fx_on_him(pl, 0, 7, f->ds_fx_hand != 0);
}
static void ds_fx_sheath(void* pl, int index, int id) {
    void* sheath = api->players->own_weapon_model(pl, 1);
    if (!sheath) return;
    void* fx = api->game->effect_joint(kEfl39[index], sheath, -1, nullptr, nullptr, 0xFFFFFFFFu, 0xFFFFFFFFu);
    if (fx) api->game->register_effect(fx, pl, 1, id);   // EFCT_TYPE_ERASE_RESET
}
static void ds_fx_flash(void* pl) {
    api->game->kill_effect(pl, kIdFlash);
    ds_fx_on_him(pl, 1, kIdFlash, sheath_in_hand(pl));
}
void ds_charge_fx_update(void* pl, VergilFields* f) {
    if (api->version < 15) return;
    const uint32_t atck = at<uint32_t>(pl, pf::kAtckId);
    const bool jr_cut = atck == ds::kIdCutJr || atck == ds::kIdAirCutJr;
    const bool begin = f->ds_fx_wait <= 0.0f && (f->ds_enable_seq || f->ds_tame_time > 0.0f);   // isBeginEffect
    const bool comp = f->ds_just_time > 0.0f || f->ds_just_release;                            // isCompEffect
    if (f->ds_update && (begin || comp) && !jr_cut) {                                          // isUpdateEffect
        if (f->ds_fx_phase == 0) {
            if (!begin) return;
            ds_fx_glow(pl, f);
            play_loop_sound(pl, kBankStyle, kSoundCutChargeLoop, nullptr, kSheathJoint);
            f->ds_fx_ins = 0;
            f->ds_fx_phase = 1;
        } else if (f->ds_fx_phase == 1 && !comp && sheath_in_hand(pl) != (f->ds_fx_hand != 0)) {
            api->game->kill_effect(pl, 7);   // the sheath changed joints: the glow follows it
            ds_fx_glow(pl, f);
        } else if (f->ds_fx_phase == 1 && comp) {
            api->game->kill_effect(pl, 7);
            ds_fx_flash(pl);
            ds_fx_sheath(pl, 5, 8);
            stop_loop_sound(pl, kBankStyle, kSoundCutChargeLoop);
            ds_cue_sounds(pl);
            f->ds_fx_ins = 1;
            f->ds_fx_phase = 2;
        }
        return;
    }
    if (f->ds_fx_phase == 1 && !f->ds_fx_ins && jr_cut) {
        ds_fx_flash(pl);
        ds_cue_sounds(pl);   // SE plays the cue here too, and its reset right after stops 0x106 again
    }
    if (f->ds_fx_phase > 0) {
        for (int id = 7; id <= kIdFlash; ++id) api->game->kill_effect(pl, id);
        stop_loop_sound(pl, kBankStyle, kSoundCutChargeLoop);
        stop_loop_sound(pl, kBankStyle, kSoundCutCharged);
    }
    f->ds_fx_phase = 0;
}
