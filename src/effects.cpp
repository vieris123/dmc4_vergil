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
// the group a player's effect plays: `group` (0 = the base variant), its DT variant while his DT effects are on (SE: the
// form shown, mDevilType, or mDevilEffectFix): bits 0-28 move 3 up, the costume bits 29-31 stay
static uint32_t dt_shifted(uint32_t group) { return ((group & 0x1FFFFFFFu) << 3 & 0x1FFFFFFFu) | (group & 0xE0000000u); }
uint32_t fx_group(void* pl, uint32_t group) {
    if (!group) group = kFxGroup;
    const VergilFields* fields = pl ? fields_of(pl) : nullptr;
    if (!fields || !(fields->dt_type || fields->dt_effect_fix)) return group;
    return dt_shifted(group);
}
// the base variant's DT group, in either form (effects SE only plays in Devil Trigger)
uint32_t dt_fx_group() { return dt_shifted(kFxGroup); }

namespace {
constexpr uint32_t kAllMasks = 0xFFFFFFFFu;     // a group / material mask taking every record
constexpr int kEraseReset = 1;                  // register_effect's type EFCT_TYPE_ERASE_RESET
constexpr int kFollowParent = -1000;            // spawn_fx's joint: follow the parent itself, not one of its joints

// list 0x39's entry, NULL past the list
const char* efl39(int index) { return index >= 0 && index < kEfl39Count ? kEfl39[index] : nullptr; }

// the spawns' core: `path` following `parent` (joint kFollowParent: api->game->effect on line 0x14) or one of its joints
// (a joint number, -1 = the root: effect_joint), with these group / material masks; id >= 0 registers it on `player`
// under that id (EFCT_TYPE_ERASE_RESET: an action change erases it; player_fx_kill / player_fx_end end it)
void* spawn_fx(void* player, const char* path, void* parent, int joint, uint32_t group, uint32_t material, int id) {
    if (!path || !parent) return nullptr;
    void* effect = joint == kFollowParent
                       ? api->game->effect(path, parent, kEffectLine, group, material, 0, nullptr, nullptr)
                       : api->game->effect_joint(path, parent, joint, nullptr, nullptr, group, material);
    if (effect && id >= 0) api->game->register_effect(effect, player, kEraseReset, id);
    return effect;
}
} // namespace

// SE setEffectConst (following) / setEffectStayDir (placed) on a shell
void shell_fx(dmc4_shell shell, int id, bool follow, uint32_t group) {
    if (id >= 0 && id < kEfl39Count && api->shells->effect)
        api->shells->effect(shell, kEfl39[id], follow ? 1 : 0, fx_group(api->shells->owner(shell), group));
}
// one following a player (createSSwordCircle's summon on him)
void player_fx(void* pl, int id) {
    spawn_fx(pl, efl39(id), pl, kFollowParent, fx_group(pl, 0), kAllMasks, -1);
}

// one on a joint of his (SE setEffectConst / setEffectStayQuat at a joint); id >= 0 registers it so player_fx_end can
// finish it
void player_fx_joint(void* pl, int index, int joint, int id) {
    spawn_fx(pl, efl39(index), pl, joint, fx_group(pl, 0), kAllMasks, id);
}
void player_fx_end(void* pl, int id) { api->game->finish_effect(pl, id); }
// one following him as player_fx, registered under id (EFCT_TYPE_ERASE_RESET: an action change erases it) so that
// player_fx_kill / player_fx_end can end it (SE setEffectConst with an id, e.g. Starfall's dive glow, kFxBeowulfGlow)
void player_fx_reg(void* pl, int index, int id, bool ground, uint32_t group) {
    const char* path = efl39(index);
    if (!path) return;
    const uint32_t material = ground ? api->game->ground_material(pl) : kAllMasks;
    spawn_fx(pl, path, pl, kFollowParent, fx_group(pl, group), material, id);
}
void player_fx_kill(void* pl, int id) { api->game->kill_effect(pl, id); }
// an .efl by path following him as player_fx_reg's, registered under id (the Starfall bounce's upturned dive glow)
void* player_fx_path(void* pl, const char* path, int id) {
    return spawn_fx(pl, path, pl, kFollowParent, fx_group(pl, 0), kAllMasks, id);
}
// one placed (SE setEffectStayQuat), registered on him under id (erased with id's kill)
void player_fx_stay(void* pl, int index, const float* pos3, const float* quat4, int id, uint32_t group) {
    const char* path = efl39(index);
    if (!path) return;
    const float position[4] = {pos3[0], pos3[1], pos3[2], 0.0f};
    void* effect = api->game->effect(path, pl, kEffectLine, fx_group(pl, group), kAllMasks, 1, position, quat4);
    if (effect && id >= 0) api->game->register_effect(effect, pl, kEraseReset, id);
}
// one following a model of his (SE setEffectConst on a weapon), registered on him under id (-1: not)
void model_fx(void* pl, void* model, int index, int id, uint32_t group) {
    spawn_fx(pl, efl39(index), model, kFollowParent, fx_group(pl, group), kAllMasks, id);
}
// one following another unit (SE setEffectConst on an enemy)
void unit_fx(void* unit, int index, uint32_t group) {
    spawn_fx(nullptr, efl39(index), unit, kFollowParent, group ? group : kFxGroup, kAllMasks, -1);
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
    for (const MefElement& element : kMef)
        if (element.work == work) return &element;
    return nullptr;
}

// Euler degrees -> quaternion (x y z w), X then Y then Z
static void euler_quat(const float degrees[3], float quat[4]) {
    constexpr float kHalfDegree = 0.0087266463f;   // degrees / 2 in radians
    const float cx = std::cos(degrees[0] * kHalfDegree), sx = std::sin(degrees[0] * kHalfDegree);
    const float cy = std::cos(degrees[1] * kHalfDegree), sy = std::sin(degrees[1] * kHalfDegree);
    const float cz = std::cos(degrees[2] * kHalfDegree), sz = std::sin(degrees[2] * kHalfDegree);
    quat[0] = sx * cy * cz - cx * sy * sz;
    quat[1] = cx * sy * cz + sx * cy * sz;
    quat[2] = cx * cy * sz - sx * sy * cz;
    quat[3] = cx * cy * cz + sx * sy * sz;
}
static void quat_mul(const float first[4], const float second[4], float out[4]) {   // first * second
    out[0] = first[3] * second[0] + first[0] * second[3] + first[1] * second[2] - first[2] * second[1];
    out[1] = first[3] * second[1] - first[0] * second[2] + first[1] * second[3] + first[2] * second[0];
    out[2] = first[3] * second[2] + first[0] * second[1] - first[1] * second[0] + first[2] * second[3];
    out[3] = first[3] * second[3] - first[0] * second[0] - first[1] * second[1] - first[2] * second[2];
}

// rMotionEffect's target codes: 0x0A / 0x0B the held short weapon (here the Yamato), 0x14 / 0x15 the long weapon (the
// summoned swords: no model, skipped); anything else = him
constexpr uint8_t kTargetShortFirst = 0x0A, kTargetShortLast = 0x0B, kTargetLongFirst = 0x14, kTargetLongLast = 0x15;
static void* mef_spawn(void* pl, const MefElement& element, uint32_t& seed, bool dt_variant = false) {
    const uint32_t group = dt_variant ? dt_fx_group() : fx_group(pl, 0);
    void* target = pl;
    if (element.target >= kTargetShortFirst && element.target <= kTargetShortLast) target = api->players->own_weapon_model(pl, 0);
    else if (element.target >= kTargetLongFirst && element.target <= kTargetLongLast) return nullptr;
    if (!target) return nullptr;
    float degrees[3];
    for (int axis = 0; axis < 3; ++axis)
        degrees[axis] = element.rot[axis] + (element.rnd[axis] ? (rnd_unit(seed) * 2.0f - 1.0f) * element.rnd[axis] : 0.0f);
    float turn[4];
    euler_quat(degrees, turn);
    const uint32_t material = element.material ? api->game->ground_material(pl) : kAllMasks;
    if (element.konst) return api->game->effect_joint(element.path, target, element.bone, element.ofs, turn, group, material);
    // placed: the target's position, the offset turned by his yaw (on the ground: no height offset)
    const float yaw = at<float>(pl, pf::kRotNow);
    const float offset[3] = {element.ofs[0], element.ground ? 0.0f : element.ofs[1], element.ofs[2]};
    float position[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    offset_by_yaw(unit_pos(target), yaw, offset, position);
    const float yaw_turn[4] = {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
    float rotation[4];
    quat_mul(yaw_turn, turn, rotation);
    return api->game->effect(element.path, pl, kEffectLine, group, material, 1, position, rotation);
}

// combo C's mash loop (motion 0x10D) spawns its slashes (element 300, ec130_03v0, following him) at frames 0, 12 and
// 24 of every loop, each playing out its own life: they went on well after the mash stopped. Ours (the user,
// 2026-12-14: "it should stop when the mashing stops"): registered under kFxBarrage and faded when the motion ends
constexpr uint32_t kBarrageMotion = 0x10D;
// DT Lunar Phase's finisher (0x356): SE plays it in Devil Trigger only, so its rise effects (ec130_14v4 / 14x6) have DT
// groups only. Ours, it is Rising Sun in either form (beowulf.cpp): its effects play their DT variant whatever his form
// ("I see no effects", the user 2026-12-14, in human form)
constexpr uint32_t kRisingSunMotion = 0x356;
constexpr uint16_t kBarrageWork = 300;

// one motion-effect element by its work value, as a motion would spawn it (the Starfall bounce borrows the trick's trail)
void motion_effect(void* pl, uint16_t work) {
    const MefElement* element = mef_element(work);
    if (!element) return;
    uint32_t seed = seed_for(pl, work);
    mef_spawn(pl, *element, seed);
}

void motion_effects_update(void* pl, VergilFields* fields) {
    const uint32_t motion = dmc5_motion_key(pl);   // the DMC5 moves by attack id (dmc5.cpp), every other by motion
    const float now = frame(pl);
    const bool fresh = motion != fields->fx_motion || now < fields->fx_frame;   // a new motion, or it started over
    if (fields->fx_motion == kBarrageMotion && motion != kBarrageMotion) player_fx_end(pl, kFxBarrage);
    // a fresh motion fires the triggers from about its first frame on, not every one before it: a motion requested partway
    // in skips the effects of the part it left out (Rising Sun plays DT Lunar Phase's finisher from frame 36, and the
    // skipped kicks' effects, frames 18 / 22 / 34, all burst on its first tick: "rising sun effects are off", the user
    // 2026-12-14). kFreshLookback frames back covers a motion already a tick or two in when this first sees it
    constexpr float kFreshLookback = 2.0f;
    const float since = fresh ? now - kFreshLookback : fields->fx_frame;
    fields->fx_motion = (uint16_t)motion;
    fields->fx_frame = now;
    uint32_t seed = seed_for(pl, motion);
    const bool dt_variant = motion == kRisingSunMotion;
    for (const FxTrigger& trigger : kFxTriggers) {
        if (trigger.motion != motion) continue;
        if ((float)trigger.frame <= since || (float)trigger.frame > now) continue;
        const MefElement* element = mef_element(trigger.work);
        if (!element) continue;
        void* effect = mef_spawn(pl, *element, seed, dt_variant);
        if (effect && element->work == kBarrageWork) api->game->register_effect(effect, pl, kEraseReset, kFxBarrage);
    }
    for (int index = 0; index < kDmc5FxCount; ++index) {
        const Dmc5FxTrigger& trigger = kDmc5Fx[index];
        if (trigger.key != motion) continue;
        if ((float)trigger.frame <= since || (float)trigger.frame > now) continue;
        if (const MefElement* element = mef_element(trigger.work)) mef_spawn(pl, *element, seed);
    }
}

// ---- the Judgement Cut charge glow and its perfect-timing cue (SE uPlayerVergil::updateDSlashChargeEffect 0x4EE2B0) ----
// From cDSlashCtrl (ds_update): once melee has charged DSlash_EffectTameFrame (5) frames, a glow on the sheath (list 0x39
// #0 ec130_06v0, createDSlashChargeEffect: on uPlWpVergilYamato::mpSheath, kFxCutGlow). When the just window opens
// (mJustTime > 0: the motion's just frame reached while charging, or the 90-frame charge loop's), the glow goes and the
// cue comes: a flash on him (#1 ec130_06v6, at joint 151) and the charged glow on the sheath (#5 ec130_06v4,
// kFxCutCharged). A just-release cut fired before the cue (attack 17 / 23) still flashes. All of it goes when the charge
// ends (resetDSlashChargeEffect: ids 7-10). Group and material masks: all, as SE's calls. Sounds (style bank, on his
// joint 151 as SE's): the charge loop 0x104 with the glow; at the cue the loop stops and 0x105 + 0x106 play; the reset
// stops 0x104 and 0x106. Not ported: the DT versions (#0x5C / #0x5D on him, ids 9 / 10) and their hiding rules.
// SE puts the glow (#0) and the flash (#1) on his joint 151, where the sheath hangs at his hip; here the sheath is often
// in his left hand (joint 153, bit 13: his idle, his attacks), so they hung at his hip (the user, 2026-12-05). With the
// sheath in his hand they play copies on 153 (tools/make_sheath_fx.py: ec130_06v0_hand / ec130_06v6_hand; the sheath
// sits on its joint with no offset, so the offsets fit), and the glow is spawned again when the sheath changes joints.
// (A record's joint is looked up on him even when the effect hangs on the sheath model: #5, authored on joint 0 for the
// sheath, is the one that works there.) The flash has an id (kFxCutFlash, ours) so the charge's reset ends it, as SE's
// EFCT_TYPE_ERASE_RESET.
constexpr int kEflCutGlow = 0, kEflCutFlash = 1, kEflCutCharged = 5;   // list 0x39 #0 / #1 / #5
constexpr const char* kCutGlowHand = "effect\\efl\\pl030\\ec130_06v0_hand";
constexpr const char* kCutFlashHand = "effect\\efl\\pl030\\ec130_06v6_hand";
constexpr int kSoundCutChargeLoop = 0x104, kSoundCutCue = 0x105, kSoundCutCharged = 0x106;   // SE 0x4EE2B0 / 0x4EDCC0
constexpr int kSheathJoint = 151;
constexpr int kRootJoint = -1;
static void ds_cue_sounds(void* pl) {
    play_sound(pl, kBankStyle, kSoundCutCue, nullptr, kSheathJoint);
    play_loop_sound(pl, kBankStyle, kSoundCutCharged, nullptr, kSheathJoint);   // the reset stops it
}
static bool sheath_in_hand(void* pl) { return api->players->motion_seq(pl, 0, 13, 1) != 0; }
static void ds_fx_on_him(void* pl, int index, int id, bool hand) {
    const char* path = efl39(index);
    if (hand && index == kEflCutGlow) path = kCutGlowHand;
    if (hand && index == kEflCutFlash) path = kCutFlashHand;
    spawn_fx(pl, path, pl, kRootJoint, kAllMasks, kAllMasks, id);
}
static void ds_fx_glow(void* pl, VergilFields* fields) {
    fields->ds_fx_hand = sheath_in_hand(pl) ? 1 : 0;
    ds_fx_on_him(pl, kEflCutGlow, kFxCutGlow, fields->ds_fx_hand != 0);
}
static void ds_fx_sheath(void* pl, int index, int id) {
    spawn_fx(pl, efl39(index), api->players->own_weapon_model(pl, 1), kRootJoint, kAllMasks, kAllMasks, id);
}
static void ds_fx_flash(void* pl) {
    api->game->kill_effect(pl, kFxCutFlash);
    ds_fx_on_him(pl, kEflCutFlash, kFxCutFlash, sheath_in_hand(pl));
}
void ds_charge_fx_update(void* pl, VergilFields* fields) {
    const uint32_t atck = at<uint32_t>(pl, pf::kAtckId);
    const bool jr_cut = atck == ds::kIdCutJr || atck == ds::kIdAirCutJr;
    const bool begin = fields->ds_fx_wait <= 0.0f && (fields->ds_enable_seq || fields->ds_tame_time > 0.0f);   // isBeginEffect
    const bool comp = fields->ds_just_time > 0.0f || fields->ds_just_release;                                 // isCompEffect
    if (fields->ds_update && (begin || comp) && !jr_cut) {                                                    // isUpdateEffect
        if (fields->ds_fx_phase == 0) {
            if (!begin) return;
            ds_fx_glow(pl, fields);
            play_loop_sound(pl, kBankStyle, kSoundCutChargeLoop, nullptr, kSheathJoint);
            fields->ds_fx_ins = 0;
            fields->ds_fx_phase = 1;
        } else if (fields->ds_fx_phase == 1 && !comp && sheath_in_hand(pl) != (fields->ds_fx_hand != 0)) {
            api->game->kill_effect(pl, kFxCutGlow);   // the sheath changed joints: the glow follows it
            ds_fx_glow(pl, fields);
        } else if (fields->ds_fx_phase == 1 && comp) {
            api->game->kill_effect(pl, kFxCutGlow);
            ds_fx_flash(pl);
            ds_fx_sheath(pl, kEflCutCharged, kFxCutCharged);
            stop_loop_sound(pl, kBankStyle, kSoundCutChargeLoop);
            ds_cue_sounds(pl);
            fields->ds_fx_ins = 1;
            fields->ds_fx_phase = 2;
        }
        return;
    }
    if (fields->ds_fx_phase == 1 && !fields->ds_fx_ins && jr_cut) {
        ds_fx_flash(pl);
        ds_cue_sounds(pl);   // SE plays the cue here too, and its reset right after stops 0x106 again
    }
    if (fields->ds_fx_phase > 0) {
        // the reset (SE resetDSlashChargeEffect: 7-10, the DT ids 9 / 10 never made here) and our flash
        for (int id = kFxCutGlow; id <= kFxCutFlash; ++id) api->game->kill_effect(pl, id);
        stop_loop_sound(pl, kBankStyle, kSoundCutChargeLoop);
        stop_loop_sound(pl, kBankStyle, kSoundCutCharged);
    }
    fields->ds_fx_phase = 0;
}
