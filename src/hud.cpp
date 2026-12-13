// hud.cpp: SE Vergil's HUD on Dante's cockpit (Vibed/Vergil/hud.md; the files and their rules: hud_files.md). His
// character file's <cockpit> hides Dante's HP, DT, style, Pandora, Royal Guard, weapon icons and gold orbs and loads
// the converted SE layout (unit 1 = cockpit_v: HP, DT, gold orbs, the weapon carousel) and the baked emblem
// flipbooks (units 2-5 = emblem_v .. emblem_v4); dmc4_hook (sdk/Cockpits, API 20 api->hud) draws them with the
// cockpit and calls hud_tick after the cockpit's own update, in his context. hud_tick drives them as SE's
// uHUD_GUI_Vergil / uHUD_GUI_VergilSub do (rgui_se.md section 3): SE's sequences replayed from hud_data.inc (generated
// from the converter's manifest), the piece rules' numbers, the emblem showing the Doppelganger instead of
// Concentration (the user, 2026-12-12: idle = none, SE's level 0 / 1 / 2 looks = no / short / long delay, the level-up
// burst on a summon or mode change). The Concentration bar isn't converted (hidden until its replacement).
// The HUD shows and fades with the cockpit (120 frames after a change, then 15: SE's flows have the same numbers); the
// weapon carousel has its own (shown after a weapon change), as SE's separate weapon HUD.
// On damage the three HP instances shake (SE initShake / moveShake); a weapon change plays sound 63 (SE's common 63; the
// same bank and id Dante's cockpit used); gold orbs show in the modes that have them (API 21 hud->gold_orbs).
#include "vergil.hpp"

#include <cmath>
#include <cstring>

namespace {

namespace hud_data {
struct Key {
    float frame;
    float value[4];
    uint8_t linear;
};
struct Track {
    uint8_t prop;   // Prop
    uint16_t count;
    const Key* keys;
};
struct At0 {
    float disp, spr;
    float pos[4], scale[4], color[4];
    float prio;
};
struct ClipSprite {
    int16_t sprite;
    int16_t loop_frames;   // -1 = plays straight
    int16_t loop_start;
    uint8_t fixed;         // a value clip: the frame comes from code
    At0 at0;
    float rot;
    uint16_t blend[3];
    uint8_t track_count;
    const Track* tracks;
};
struct Clip {
    const char* name;
    int frame_count;
    int sprite_count;
    const ClipSprite* sprites;
};
struct Fill {
    uint8_t green;
    int16_t sprite, wedge, group, strip_u0, strip_width, wedge_min_texels;
    int key_count;
    const Key* keys;
};
struct Lightning {
    int max_orbs, clip, sprite;
    float texel_width;
};
struct EmblemFrame {
    uint8_t unit;   // 0-3 = emblem_v .. emblem_v4
    uint16_t spr;
};
struct EmblemState {
    float ticks_per_frame;
    uint8_t loop;
    int count;
    const EmblemFrame* frames;
};
enum Prop : uint8_t { kPropDisp, kPropSpr, kPropPos, kPropScale, kPropColor, kPropPrio };
#include "hud_data.inc"
} // namespace hud_data
using namespace hud_data;

constexpr int kUnitMain = 1, kUnitEmblemFirst = 2;   // vergil.xml's <unit> order
constexpr int kWeaponSpriteFirst = 60, kWeaponSpriteLast = 68;
constexpr int kEmblemIdle = 0, kEmblemBurst = 5;     // kEmblemStates: idle lv0 lv1 lv2 lvup_0_1 lvup_1_2
constexpr float kShowFrames = 120.0f, kFadeFrames = 15.0f;
constexpr float kHealFlashRise = 1000.0f;            // a rise of at least this starts the heal flash (SE)
constexpr float kSeToHud = 2.0f / 3.0f;              // SE's 1080p GUI units -> the 720p HUD
// SE moveShake: y = file y + offset, -a, +a, 0 a cycle; a = 9, then 3 less a cycle (at least 5); 5 cycles (SE units)
constexpr int kShakeCycles = 5, kShakeStart = 9, kShakeStep = 3, kShakeMin = 5;
constexpr int kWeaponChangeSound = 63;
constexpr int kCarouselWeapons = 3;                  // the carousel's weapons, by id from wp::kYamato (Yamato, Beowulf, Force Edge)
constexpr int kGoldClips = (int)(sizeof kClipGold / sizeof kClipGold[0]);   // GOLD_ORB_000 (none) and up
// Every counter here steps once a tick (hud_tick runs once per cockpit update), not by the delta: SE's flows count frames.

struct Values {
    float disp, spr;
    float pos[4], scale[4], color[4];
    float prio, rot;
    uint16_t blend[3];
};

struct HudState {
    void* player = nullptr;
    uint32_t last_tick = 0;   // g_hud_ticks when this player's HUD last ticked: the stalest entry is the one reused
    float green_shown = -1.0f, red_shown = -1.0f, last_hp = -1.0f;
    int heal_flash_ticks = 0;
    int shake_tick = -1;   // the HP shake's tick, -1 = still
    float lightning_frame = 0.0f;
    int weapon_index = -1, weapon_clip = -1;
    float weapon_frame = 0.0f, weapon_timer = 0.0f;
    int emblem_state = -1;
    float emblem_ticks = 0.0f, burst_ticks = -1.0f;
};
// one per player with his HUD (players 1 / 2; hud_forget frees a destroyed player's)
HudState g_states[4];
uint32_t g_hud_ticks = 0;

// the player's HUD state: his own, else a free one, else the one ticked longest ago (a player gone without hud_forget),
// so two players ticking every frame never share one
HudState& state_of(void* player) {
    ++g_hud_ticks;
    HudState* reuse = nullptr;
    for (HudState& hud_state : g_states) {
        if (hud_state.player == player) {
            hud_state.last_tick = g_hud_ticks;
            return hud_state;
        }
        if (!hud_state.player) {
            if (!reuse || reuse->player) reuse = &hud_state;
        } else if (!reuse || (reuse->player && g_hud_ticks - hud_state.last_tick > g_hud_ticks - reuse->last_tick)) {
            reuse = &hud_state;
        }
    }
    *reuse = HudState{};
    reuse->player = player;
    reuse->last_tick = g_hud_ticks;
    return *reuse;
}

void play_keys(const Key* keys, int count, float frame, float out[4]) {
    int index = 0;
    for (int key_index = 0; key_index < count; ++key_index) {
        if (keys[key_index].frame <= frame) index = key_index;
        else break;
    }
    const Key& key = keys[index];
    if (!key.linear || index + 1 >= count || key.frame > frame) {
        std::memcpy(out, key.value, sizeof(key.value));
        return;
    }
    const Key& next_key = keys[index + 1];
    const float share = (frame - key.frame) / (next_key.frame - key.frame);
    for (int component = 0; component < 4; ++component) {
        out[component] = key.value[component] + (next_key.value[component] - key.value[component]) * share;
    }
}

// a sprite's own frame from the clip frame (SE cGUIObject::setCurrentFrame: each object loops at its own length)
float object_frame(const ClipSprite& clip_sprite, float frame) {
    if (clip_sprite.loop_frames >= 0 && frame > clip_sprite.loop_frames + 1) {
        return std::fmod(frame, (float)(clip_sprite.loop_frames + 1)) + clip_sprite.loop_start;
    }
    return frame;
}

Values sample(const ClipSprite& clip_sprite, float frame) {
    Values values;
    values.disp = clip_sprite.at0.disp;
    values.spr = clip_sprite.at0.spr;
    std::memcpy(values.pos, clip_sprite.at0.pos, sizeof(values.pos));
    std::memcpy(values.scale, clip_sprite.at0.scale, sizeof(values.scale));
    std::memcpy(values.color, clip_sprite.at0.color, sizeof(values.color));
    values.prio = clip_sprite.at0.prio;
    values.rot = clip_sprite.rot;
    std::memcpy(values.blend, clip_sprite.blend, sizeof(values.blend));
    const float own_frame = object_frame(clip_sprite, frame);
    for (int track_index = 0; track_index < clip_sprite.track_count; ++track_index) {
        const Track& track = clip_sprite.tracks[track_index];
        float value[4];
        play_keys(track.keys, track.count, own_frame, value);
        switch (track.prop) {
        case kPropDisp: values.disp = value[0]; break;
        case kPropSpr: values.spr = value[0]; break;
        case kPropPos: values.pos[0] = value[0]; values.pos[1] = value[1]; break;
        case kPropScale: values.scale[0] = value[0]; values.scale[1] = value[1]; break;
        case kPropColor: std::memcpy(values.color, value, sizeof(value)); break;
        case kPropPrio: values.prio = value[0]; break;
        }
    }
    return values;
}

// colour x fade: the alpha-blended sprites fade by their alpha; the ONE / ONE lightning and the premultiplied emblem
// (blend source ONE) ignore alpha, so all four channels
void set_color(dmc4_hud_sprite* sprite, const float color[4], float fade) {
    const bool all_channels = sprite->blend_src == 1;
    for (int channel = 0; channel < 4; ++channel) {
        const float scaled = color[channel] * ((all_channels || channel == 3) ? fade : 1.0f);
        sprite->color[channel] = (uint8_t)std::lround(std::fmin(std::fmax(scaled, 0.0f), 255.0f));
    }
}

void write(void* hud, int unit, const Values& values, int index, float fade, float y_offset = 0.0f) {
    dmc4_hud_sprite* sprite = api->hud->sprite(hud, unit, index);
    if (!sprite) return;
    sprite->shown = values.disp >= 0.5f && fade > 0.0f ? 1 : 0;
    sprite->frame = (uint16_t)std::lround(values.spr);
    sprite->x = (int32_t)std::lround(values.pos[0] * 16.0f);   // attrFlag 0x14: positions in 1/16 px
    sprite->y = (int32_t)std::lround((values.pos[1] + y_offset) * 16.0f);
    sprite->rot = (uint16_t)(std::lround(values.rot) & 0xFFF);
    sprite->scale_w = (int32_t)std::lround(values.scale[0]);
    sprite->scale_h = (int32_t)std::lround(values.scale[1]);
    sprite->prio = (int32_t)std::lround(values.prio);   // the files' order: a LOWER prio is drawn on top in DX9
    sprite->blend_src = values.blend[0];
    sprite->blend_dst = values.blend[1];
    sprite->blend_op = values.blend[2];
    set_color(sprite, values.color, fade);
}

void apply_clip(void* hud, int clip_index, float frame, float fade, float y_offset = 0.0f) {
    const Clip& clip = kClips[clip_index];
    for (int sprite_index = 0; sprite_index < clip.sprite_count; ++sprite_index) {
        const ClipSprite& clip_sprite = clip.sprites[sprite_index];
        write(hud, kUnitMain, sample(clip_sprite, frame), clip_sprite.sprite, fade, y_offset);
    }
}

// the HP shake's offset this tick (720p px), and the next tick
float shake_offset(HudState& hud_state) {
    if (hud_state.shake_tick < 0) return 0.0f;
    const int cycle = hud_state.shake_tick / 3, phase = hud_state.shake_tick % 3;
    if (cycle >= kShakeCycles) {
        hud_state.shake_tick = -1;
        return 0.0f;
    }
    int amplitude = kShakeStart - kShakeStep * cycle;
    if (amplitude < kShakeMin) amplitude = kShakeMin;
    ++hud_state.shake_tick;
    return (phase == 0 ? -amplitude : phase == 1 ? amplitude : 0) * kSeToHud;
}

const ClipSprite* clip_sprite_of(int clip_index, int sprite) {
    const Clip& clip = kClips[clip_index];
    for (int sprite_index = 0; sprite_index < clip.sprite_count; ++sprite_index) {
        if (clip.sprites[sprite_index].sprite == sprite) return &clip.sprites[sprite_index];
    }
    return nullptr;
}

void hide(void* hud, int unit, int sprite) {
    if (dmc4_hud_sprite* hud_sprite = api->hud->sprite(hud, unit, sprite)) hud_sprite->shown = 0;
}

// HP (SE uHUD_GUI_Base::moveHPGauge): frames and caps by max HP; the green bars follow HP (rise at once, fall 250 a
// tick), the red trail falls 50 a tick (and shows the full max while HP is in danger, <= 2000); each bar's visible
// part is cut from its frame in the loaded .anm (texels from SE's mask keys) plus the slanted wedge at its start
void update_hp(void* hud, HudState& hud_state, float hp, float max_hp, float fade) {
    if (hud_state.green_shown < 0.0f) hud_state.green_shown = hud_state.red_shown = hud_state.last_hp = hp;
    if (hp - hud_state.last_hp >= kHealFlashRise) hud_state.heal_flash_ticks = kHealFlashTicks + 1;
    if (hp < hud_state.last_hp) hud_state.shake_tick = 0;   // damage (SE initShake)
    const float shake = shake_offset(hud_state);
    apply_clip(hud, kClipHpFrames, max_hp / kHpPerFrame - 1.0f, fade, shake);
    hud_state.last_hp = hp;
    hud_state.green_shown = hp > hud_state.green_shown ? hp : std::fmax(hp, hud_state.green_shown - kGreenFallPerTick);
    hud_state.red_shown = hud_state.green_shown > hud_state.red_shown
                              ? hud_state.green_shown
                              : std::fmax(hud_state.green_shown, hud_state.red_shown - kRedFallPerTick);
    const float red_value = hud_state.green_shown <= kDangerHp ? max_hp : hud_state.red_shown;
    float flash_color[4] = {};
    const bool flashing = hud_state.heal_flash_ticks > 0;
    if (flashing) {
        const int ticks_in = kHealFlashTicks + 1 - hud_state.heal_flash_ticks;
        for (int channel = 0; channel < 4; ++channel) {
            flash_color[channel] = kHealFlashStart[channel] + kHealFlashPerTick[channel] * ticks_in;
        }
        --hud_state.heal_flash_ticks;
    }
    for (const Fill& fill : kFills) {
        dmc4_hud_sprite* fill_sprite = api->hud->sprite(hud, kUnitMain, fill.sprite);
        dmc4_hud_sprite* wedge_sprite = api->hud->sprite(hud, kUnitMain, fill.wedge);
        dmc4_hud_frame_part* part = api->hud->frame_part(hud, kUnitMain, fill.group, 0);
        if (!fill_sprite || !wedge_sprite || !part) continue;
        float texels_value[4];
        play_keys(fill.keys, fill.key_count, (fill.green ? hud_state.green_shown : red_value) / kHpPerFrame, texels_value);
        const int texels = (int)std::lround(texels_value[0]);
        if (texels <= 0 || fade <= 0.0f) {
            fill_sprite->shown = 0;
            wedge_sprite->shown = 0;
            continue;
        }
        const int texel_u = fill.strip_u0 + fill.strip_width - texels;
        part->tex_u = (uint8_t)(texel_u & 0xFF);
        part->tex_high = (uint16_t)((part->tex_high & ~3u) | ((texel_u >> 8) & 3));
        part->width = (int16_t)texels;
        float color[4];
        for (int channel = 0; channel < 4; ++channel) color[channel] = fill_sprite->color_org[channel];
        if (fill.green && flashing) std::memcpy(color, flash_color, sizeof(color));
        fill_sprite->shown = 1;
        set_color(fill_sprite, color, fade);
        fill_sprite->y = fill_sprite->y_org + (int32_t)std::lround(shake * 16.0f);
        wedge_sprite->y = wedge_sprite->y_org + (int32_t)std::lround(shake * 16.0f);
        wedge_sprite->shown = texels >= fill.wedge_min_texels ? 1 : 0;
        set_color(wedge_sprite, color, fade);
    }
}

// DT (SE uHUD_GUI_Vergil::moveDTGauge): slots and end cap by max, orbs by the gauge (orb k fades in over 1000k ..
// 1000(k + 1)); in DT the lightning picked by orb count, stretched to the gauge
void update_dt(void* hud, HudState& hud_state, float dt, float max_dt, bool in_dt, float fade) {
    apply_clip(hud, kClipDtUnder, max_dt / 100.0f + 1.0f, fade);
    apply_clip(hud, kClipDtOrbs, dt * 300.0f / 10000.0f, fade);
    if (!in_dt) {
        apply_clip(hud, kClipLightningOff, 0.0f, fade);
        hud_state.lightning_frame = 0.0f;
        return;
    }
    const int orbs = (int)std::ceil(dt / 1000.0f);
    const Lightning* lightning = &kLightning[3];
    for (const Lightning& candidate : kLightning) {
        if (orbs <= candidate.max_orbs) { lightning = &candidate; break; }
    }
    apply_clip(hud, lightning->clip, hud_state.lightning_frame, fade);   // the other three hidden by its at0
    if (const ClipSprite* clip_sprite = clip_sprite_of(lightning->clip, lightning->sprite)) {
        Values values = sample(*clip_sprite, hud_state.lightning_frame);
        values.scale[0] = dt * kLightningWidthPerDt * kSeToHud * 256.0f / lightning->texel_width;
        write(hud, kUnitMain, values, lightning->sprite, fade);
    }
    hud_state.lightning_frame += 1.0f;
}

// the weapon carousel (SE uHUD_GUI_VergilSub): on a change SELECT_<new> (or _RIGHT when it isn't the old one's next),
// at its end ENABLE_<new> (a looping glow); shown for 120 frames after the change, then a 15-frame fade
void update_weapon(void* hud, HudState& hud_state, void* player) {
    const int weapon_index = held_weapon(player) - wp::kYamato;
    if (weapon_index >= 0 && weapon_index < kCarouselWeapons && weapon_index != hud_state.weapon_index) {
        if (hud_state.weapon_index < 0) {
            hud_state.weapon_clip = kClipWeaponEnable[weapon_index];   // the first one: no slide, not shown
        } else {
            hud_state.weapon_clip = kWeaponNextOf[hud_state.weapon_index] == weapon_index ? kClipWeaponSelect[weapon_index]
                                                                                            : kClipWeaponSelectRight[weapon_index];
            hud_state.weapon_timer = kShowFrames + kFadeFrames;
            api->game->player_se(player, kWeaponChangeSound);   // SE uHUD_GUI_VergilSub: common 63 on a change
        }
        hud_state.weapon_index = weapon_index;
        hud_state.weapon_frame = 0.0f;
    }
    if (hud_state.weapon_clip < 0) {
        for (int sprite = kWeaponSpriteFirst; sprite <= kWeaponSpriteLast; ++sprite) hide(hud, kUnitMain, sprite);
        return;
    }
    if (hud_state.weapon_clip != kClipWeaponEnable[hud_state.weapon_index] &&
        hud_state.weapon_frame >= kClips[hud_state.weapon_clip].frame_count) {
        hud_state.weapon_clip = kClipWeaponEnable[hud_state.weapon_index];
        hud_state.weapon_frame = 0.0f;
    }
    const float weapon_fade = hud_state.weapon_timer > kFadeFrames ? 1.0f : hud_state.weapon_timer / kFadeFrames;
    apply_clip(hud, hud_state.weapon_clip, hud_state.weapon_frame, weapon_fade);
    hud_state.weapon_frame += 1.0f;
    if (hud_state.weapon_timer > 0.0f) hud_state.weapon_timer -= 1.0f;
}

void show_emblem_frame(void* hud, int sprite, const EmblemState& emblem_state, int frame_number, float fade) {
    const EmblemFrame& frame = emblem_state.frames[frame_number];
    for (int emblem_unit = 0; emblem_unit < kEmblemUnits; ++emblem_unit) {
        dmc4_hud_sprite* hud_sprite = api->hud->sprite(hud, kUnitEmblemFirst + emblem_unit, sprite);
        if (!hud_sprite) continue;
        if (emblem_unit != frame.unit || fade <= 0.0f) {
            hud_sprite->shown = 0;
            continue;
        }
        hud_sprite->shown = 1;
        hud_sprite->frame = frame.spr;
        float color[4];
        for (int channel = 0; channel < 4; ++channel) color[channel] = hud_sprite->color_org[channel];
        set_color(hud_sprite, color, fade);
    }
}

// the emblem shows the Doppelganger: idle without it, SE's level 0 / 1 / 2 looks for its no / short / long delay, the
// level-up burst when it comes out or changes mode
void update_emblem(void* hud, HudState& hud_state, const VergilFields* fields, float fade) {
    const int wanted_state = fields && fields->dg_mode >= 1 && fields->dg_mode <= 3 ? fields->dg_mode : kEmblemIdle;
    if (wanted_state != hud_state.emblem_state) {
        if (hud_state.emblem_state >= 0 && wanted_state != kEmblemIdle) hud_state.burst_ticks = 0.0f;
        hud_state.emblem_state = wanted_state;
        hud_state.emblem_ticks = 0.0f;
    }
    const EmblemState& emblem_state = kEmblemStates[hud_state.emblem_state];
    int frame_number = (int)(hud_state.emblem_ticks / emblem_state.ticks_per_frame);
    frame_number = emblem_state.loop ? frame_number % emblem_state.count
                                     : (frame_number < emblem_state.count ? frame_number : emblem_state.count - 1);
    show_emblem_frame(hud, kEmblemSprite, emblem_state, frame_number, fade);
    hud_state.emblem_ticks += 1.0f;
    const EmblemState& burst = kEmblemStates[kEmblemBurst];
    const int burst_frame = hud_state.burst_ticks >= 0.0f ? (int)(hud_state.burst_ticks / burst.ticks_per_frame) : -1;
    if (burst_frame >= 0 && burst_frame < burst.count) {
        show_emblem_frame(hud, kBurstSprite, burst, burst_frame, fade);
        hud_state.burst_ticks += 1.0f;
    } else {
        hud_state.burst_ticks = -1.0f;
        for (int emblem_unit = 0; emblem_unit < kEmblemUnits; ++emblem_unit) hide(hud, kUnitEmblemFirst + emblem_unit, kBurstSprite);
    }
}

void hud_tick(void* player, void* hud, int shown, int alpha, void*) {
    if (!player || !hud) return;
    HudState& hud_state = state_of(player);
    const VergilFields* fields = fields_of(player);
    const bool in_dt = fields && fields->dt_req != 0;
    // SE shows its HUD while locked on, in DT, and (ours) while the Doppelganger is out or the emblem bursts
    const bool locked_on = lock_held(player);
    if (locked_on || in_dt || (fields && fields->dg_mode != 0) || hud_state.burst_ticks >= 0.0f) api->hud->keep_shown(hud);
    const float fade = shown ? alpha / 255.0f : 0.0f;
    float max_hp = 0.0f, max_dt = 0.0f;
    const float hp = api->players->hit_points(player, &max_hp);
    const float dt = api->players->dt_gauge(player, &max_dt);
    update_hp(hud, hud_state, hp, max_hp, fade);
    update_dt(hud, hud_state, dt, max_dt, in_dt, fade);
    const int gold_orbs = api->hud->gold_orbs();
    const int gold_clip = gold_orbs <= 0 ? 0 : gold_orbs < kGoldClips ? gold_orbs : kGoldClips - 1;
    apply_clip(hud, kClipGold[gold_clip], 0.0f, fade);   // GOLD_ORB_000 = none
    update_weapon(hud, hud_state, player);
    update_emblem(hud, hud_state, fields, fade);
}

} // namespace

void hud_forget(void* player) {
    for (HudState& hud_state : g_states) {
        if (hud_state.player == player) hud_state = HudState{};
    }
}

void register_hud() {
    if (!api->hud) return;
    api->hud->set_tick(self, character, &hud_tick, nullptr);
}
