// devil.cpp: his Devil Trigger (V6.1; SE uPlayerVergil::checkDevilTrigger 0x4EEC70, reqMajin 0x4EE900, reqVergil
// 0x4EE9E0, updateChgDevilType 0x4EEFA0, setupMajinModel 0x4F4FC0; Vibed/Vergil/v6_dt_research.md).
//
// The gauge is the base's: uPlayer::main (DX9 0x7A7DC0) runs it while slot 134 says DT (the entry's 1500 on the first
// frame, the hold from slot 139, the drain from slot 137, HP back from slot 138), and uPlayer::checkDevilTrigger
// 0x804AD0 (slot 144) answers a press (60 frames apart, 3000 to go in) and an empty gauge in DT. The stats are DX9
// Dante's reqMajin 0x7B6050 / reqDante 0x7B53B0 writes (his values equal SE Vergil's: 1.5 dealt / 0.5 taken by the DT
// mode, 1.1 speed). The models: the hook's set_form (character file <dt>), the swap 22 ticks after the press going in,
// 15 going out, with SE's colour flash.
//
// A Doppelganger follows his form on its own tick (dt_update), stats and all, so its Devil Trigger is his.
//
// Not ported: SE's DT taunt (motion 166, effects 0x5F-0x61), the Concentration rate on the gauge (Concentration is
// dropped), DT kept across a room change (SE: sMediator's mPlDevil; ours ends with the room).
#include "vergil.hpp"

#include <cmath>

namespace {

constexpr float kDownVal = 9.09f, kHpRecover = 3.0f, kKeepFrm = 150.0f;   // pl030param SMajin (file 0x9B8..)
constexpr float kChgIn = 32.0f, kChgOut = 25.0f, kSwap = 10.0f;            // SE reqMajin's 32, mChgDevilTypeTime 25
constexpr float kBmf[4] = {1.0f, 0.7f, 0.58f, 10.0f};                     // SE mBmfVal (constructor 0x4E69F0)
constexpr uint32_t kMotOn = 50, kMotOff = 58;                             // bank 0 (pl030_01)
constexpr int kFxOn = 0x4F, kFxAura = 0x50, kFxOff = 0x51;                // list 0x39: ec130_41v0 / v1 / v2
constexpr int kActGunPose = 0xD;   // uPlayer's gun stance: the DT motion from it too, as from footwork
// uPlayer::checkDevilTrigger 0x804AD0's numbers: frames between presses, the gauge needed to go in
constexpr float kPressCooldown = 60.0f, kEntryGauge = 3000.0f;
// Judgement Cut End's finish (jce.cpp kMotionFinish) and SE Zetto_EndDevilFrame: past it a DT press is carried out
constexpr int kJceFinishMotion = 0x122;
constexpr float kJceEndDevilFrame = 90.0f;
// the Yamato air attacks that put NORMAL's wings out (SE setDevilWingParts(1) in their state functions): air combo A
// 0-2 (9-11), B 0-1 (12 / 13), the air cuts (SE's Concentration Lv2 / Lv3 ones, 21 / 22 / 24 / 25, kept as SE lists
// them; ours makes Lv1 only)
constexpr uint32_t kWingAtck[] = {9, 10, 11, 12, 13, ds::kIdAirCut, ds::kIdAirCut + 1, ds::kIdAirCut + 2,
                                  ds::kIdAirCutJr, ds::kIdAirCutJr + 1, ds::kIdAirCutJr + 2};

// DX9 Dante's reqMajin / reqDante stats (dmc4_hook API 24 devil_stats: the DT damage modes, 2 air hikes, the .dfd's
// super armour entry, the work rates x1.1)

uint32_t atck_id(void* pl) { return in_action(pl, kActAttack) ? at<uint32_t>(pl, pf::kAtckId) : 0; }

// SE checkDevilTrigger / setupShortWeaponChange: GENUINE with Beowulf as the style weapon, NORMAL otherwise; a taunt
// (lower action 23) shows NORMAL
int form_for(void* pl) {
    if (in_action(pl, kActTaunt)) return 1;
    return held_weapon(pl) == wp::kBeowulf ? 2 : 1;
}

// DX9 Dante's reqMajin / reqDante: the collision manager's DT flags (its damage mode 1 = DT_DANTE: x1.5 dealt in
// uDamage::calcPlEmCorrect 0x51B960; x0.5 taken by mPlayerID 0), the action data (air hikes), the .dfd's entry 2 (super
// armour) / 0, the speed fields
void stats(void* player, bool on) { api->players->devil_stats(player, on ? 1 : 0); }

// his DT sounds (core bank; SE updateChgDevilType / setupMajin / reqVergil, Dante's same ids: sound_use_vergil.md)
constexpr int kSoundDtStart = 0xDB, kSoundDtOn = 0xDD, kSoundDtOff1 = 0xDE, kSoundDtOff2 = 0xDC;

// SE reqMajin: a new form asked for (from human: the stats and effect 0x4F; between forms: the full change again)
void request(void* pl, VergilFields* f, int form) {
    if (f->dt_req == form) return;
    const bool from_human = !f->dt_req;
    f->dt_req = static_cast<uint8_t>(form);
    f->dt_timer = kChgIn;
    if (from_human) {
        stats(pl, true);
        player_fx_reg(pl, kFxOn, -1);
        play_sound(pl, kBankCore, kSoundDtStart);   // SE updateChgDevilType: 0xDB once as the change starts
    }
}

// SE reqVergil
void finish(void* pl, VergilFields* f) {
    if (!f->dt_req) return;
    f->dt_req = 0;
    f->dt_timer = kChgOut;
    stats(pl, false);
    player_fx_kill(pl, kFxDtAura);
    player_fx_reg(pl, kFxOff, -1);
    play_sound(pl, kBankCore, kSoundDtOff1);   // SE reqVergil: 0xDE, then 0xDC
    play_sound(pl, kBankCore, kSoundDtOff2);
}

// the moves a press waits for (SE: mReserveDevilTrigger, done by the trick's phase 3 / JCE past Zetto_EndDevilFrame 90)
bool reserved_state(void* pl) {
    const int act = at<int>(pl, pf::kAction);
    if (act == trick::kActAirTrick || act == trick::kActTrickUp) return true;
    if (atck_id(pl) == kIdJce) return !(motion_word(pl) == kJceFinishMotion && frame(pl) > kJceEndDevilFrame);
    return false;
}

// SE updateChgDevilType's flash: each channel ramps toward mBmfVal over 10 ticks before the swap and back after it
float ramp(float target, float step) {
    if (target <= 1.0f) {
        const float value = 1.0f - (1.0f - target) * 0.1f * step;
        return value < target ? target : value;
    }
    float value = target * 0.1f * step;
    if (value > target) value = target;
    return value < 1.0f ? 1.0f : value;
}

} // namespace

// slot 85 isEnableDevilTrg: DT is his (SE: the save's mIsMajin; every skill is unlocked here). The own object keeps
// uPlayer's "no", so uPlayer::checkDevilTrigger (slot 144) wouldn't look at a press without this
bool __fastcall dt_enabled(void*, void*) { return true; }

// slot 134 isDevilTrigger (SE 0x4E7080: the request, before the models change)
bool __fastcall is_devil_trigger(void* pl, void*) {
    const VergilFields* f = fields_of(pl);
    return f && f->dt_req != 0;
}
// slots 137 / 138 / 139: the gauge's drain a frame (x2 in DT Rapid Slash), HP back a frame, the hold before the drain
float __fastcall dt_down_val(void* pl, void*) { return atck_id(pl) == cb::kIdRapidDt ? kDownVal * 2.0f : kDownVal; }
float __fastcall dt_hp_recover(void*, void*) { return kHpRecover; }
float __fastcall dt_keep_frames(void*, void*) { return kKeepFrm; }

// slot 144 checkDevilTrigger: uPlayer::checkDevilTrigger 0x804AD0's rules written out (a DT press, 60 frames since the
// last, 3000 to go in; an empty gauge in DT ends it), then SE Vergil's table: from footwork / the gun pose the DT motion,
// from anything else the change in place; an air trick (and in DT Trick Up / Judgement Cut End) holds the press until
// it ends. Not calling the base's: with DT enabled, calling it (even when it said no) stopped Trick Up's reserved press
// from ever being carried out (2026-12-06). Likely the same cause as 2026-12-07's: check_atck_sub read the yoyaku char's
// stack garbage (slots.cpp); not retried. Automatic mode's auto DT isn't ported.
bool __fastcall check_devil_trigger(void* pl, void*) {
    VergilFields* f = fields_of(pl);
    if (!f || is_clone(pl)) return false;   // a clone mirrors his form
    float& timer = at<float>(pl, pf::kDtTimer);
    const float dt_gauge = at<float>(pl, pf::kDtGauge);
    const bool empty_end = f->dt_req && dt_gauge <= 0.0f;
    if (!empty_end) {
        if (timer > 0.0f || !pressed(pl, kBtnDevilTrigger)) return false;
        timer = kPressCooldown;
        at<uint8_t>(pl, pf::kDtTrg) = 1;
        if (!f->dt_req && dt_gauge < kEntryGauge) return false;
    }
    const int act = at<int>(pl, pf::kAction);
    if (!f->dt_req) {
        if (act == trick::kActAirTrick) { f->dt_reserve = 1; return false; }
        request(pl, f, form_for(pl));
        if (act == kActFootwork || act == kActGunPose) {
            api->players->set_action(pl, kActDtOn);
            return true;
        }
        return false;
    }
    if (reserved_state(pl)) { f->dt_reserve = 1; return false; }
    finish(pl, f);
    if (act == kActFootwork) {
        api->players->set_action(pl, kActDtOff);
        return true;
    }
    return false;
}

// every tick (slot 146): reservations, the form following the style weapon, the change (flash, swap), the wings
void dt_update(void* pl, VergilFields* f) {
    // SE updateEffect: rSndIf work 0 = in DT, so every voice line adds its majin layer (the demonic double voice)
    api->players->sound_work(pl, 0, f->dt_type != 0 ? 1 : 0);
    if (is_clone(pl)) {   // a Doppelganger shows his form, wings and all (no change of its own: it never triggers DT)
        // Set here, on its own tick: the player line's units move as parallel jobs (sUnit::move 0x8DC290 queues each
        // unit's move), so set_form called from his tick (doppel.cpp until 2026-12-12) freed its joints while its own
        // job was reading them (crashes at 0x9EBF46 updateWorldMatrix / 0x4477F3 under cCnsIK / 0x9E90F8, on DT off)
        const VergilFields* owner_fields = fields_of(api->players->clone_owner(pl));
        if (owner_fields) {
            const uint8_t owner_form = owner_fields->dt_type;
            if (f->dt_type != owner_form && api->players->set_form(pl, owner_form)) {
                // its stats as his (speed, air hikes, damage mode, super armour) when it goes in or out
                if ((f->dt_req != 0) != (owner_form != 0)) stats(pl, owner_form != 0);
                f->dt_type = f->dt_req = owner_form;
            }
            f->dt_wings = owner_fields->dt_wings;
        }
        api->players->set_coat_hidden(pl, f->dt_wings);
        return;
    }
    if (f->dt_reserve && !reserved_state(pl)) {
        f->dt_reserve = 0;
        if (f->dt_req) finish(pl, f);
        else request(pl, f, form_for(pl));
    }
    if (f->dt_req && f->dt_timer <= 0.0f && form_for(pl) != f->dt_req) request(pl, f, form_for(pl));
    if (f->dt_timer > 0.0f) {
        f->dt_timer -= delta(pl);
        const float timer_left = f->dt_timer;
        // the form only counts once the models changed: a refused swap is tried again next tick (until 2026-12-13 a
        // refused one left him in DT on the human body, drawn with the DT body's part mask: arms missing)
        if (timer_left <= kSwap && f->dt_type != f->dt_req && api->players->set_form(pl, f->dt_req)) {
            const bool from_human = f->dt_type == 0;
            f->dt_type = f->dt_req;
            if (from_human) {
                player_fx_reg(pl, kFxAura, kFxDtAura);   // the aura (SE id 17, EFCT_TYPE_NOT_ERASE)
                // SE setupMajin: the DT sound set (his majin footsteps) and "majin on"
                api->players->sound_set(pl, 1);
                play_sound(pl, kBankCore, kSoundDtOn);
            } else if (!f->dt_type) {
                api->players->sound_set(pl, 0);   // SE setupVergil: back to the normal set
            }
            if (!f->dt_type) f->dt_wings = 0;
        }
        float rgb[3] = {1.0f, 1.0f, 1.0f};
        // over the change's last kChgOut ticks (mChgDevilTypeTime: going in, the first 7 of 32 have no flash)
        if (timer_left > 0.0f && timer_left <= kChgOut) {
            const float step = timer_left <= kSwap ? timer_left : kChgOut - timer_left;
            const float brightness = ramp(kBmf[3], step);
            for (int channel = 0; channel < 3; ++channel) rgb[channel] = ramp(kBmf[channel], step) * brightness;
        }
        api->players->set_tint(pl, rgb);
    }
    // NORMAL: the wings come out in a Yamato air attack and go away on landing; the coat isn't drawn while they're out
    if (f->dt_type == 1) {
        const uint32_t attack = atck_id(pl);
        for (const uint32_t wing_attack : kWingAtck)
            if (attack == wing_attack) f->dt_wings = 1;
        if (api->players->is_land(pl)) f->dt_wings = 0;
    } else {
        f->dt_wings = 0;
    }
    api->players->set_coat_hidden(pl, f->dt_wings);
    if (atck_id(pl) == bw::kIdLunarDt) f->dt_effect_fix = 1;   // cleared by set_action_upper
}

// his DT body parts: pl032 0-2, the devil sword 3 (while the Yamato is in its sheath), the wings 4-6; pl033 0-4
uint32_t dt_body_parts(void* pl, const VergilFields* f) {
    if (f->dt_type == 2) return 0x1F;
    uint32_t parts = 0x07;
    if (held_weapon(pl) == wp::kYamato && api->players->motion_seq(pl, 0, 10, 2) != 2) parts |= 0x08;
    if (f->dt_wings) parts |= 0x70;
    return parts;
}

// actions 32 / 33 / 34 (SE moveActDevilTrg 0x4E7DB0 / ...Air 0x4E7E60 / ...Cancel 0x4E7F80): the DT motions
void dt_action(void* pl, int action) {
    int& phase = at<int>(pl, pf::kPhase);
    if (phase == 0) {
        api->players->set_motion(pl, action == kActDtOff ? kMotOff : kMotOn, 0, 3.0f, 0.0f, 1.0f);
        clear_speed(pl);
        open_cancels(pl);   // SE: mIsCancelCehckEnable from the start
        ++phase;
        return;
    }
    if (action != kActDtOnAir) snap(pl);
    if (!motion_end(pl)) return;
    if (action == kActDtOnAir && !api->players->is_land(pl)) fall_after_move(pl, 0.0f);
    else api->players->set_action_footwork(pl, 10.0f, 1);
}
