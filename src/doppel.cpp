// doppel.cpp: his Doppelganger (V6.2; ours, DMC5 Vergil's: the user 2026-12-06; SE Vergil has none). A clone of his
// class (dmc4_hook clones: off the main player, invincible) plays his inputs back after a delay set by the d-pad:
//   up = with him (no delay), right = a short delay, left = a long one, down = it goes;
//   another direction while it's out sets that delay (its weapon stays); the same one again gives it his held weapon
//   (the user, 2026-12-07: "clone should only change weapon on re-press of the same mode, not every mode change");
//   a second press of the same direction within kTapWindow brings it back beside him.
// Like Nero's stand (uPlNeroDevil, made in uPlayerNero::setup and kept in his struct): the clone is made once, on his
// first tick in a room, and lives as long as he does; putting it away hides it (not drawn, swords hidden, no input, no
// drain), calling it shows it beside him (the user, 2026-12-07: "do it like Nero's uPlNeroDevil, an uActor within the
// uPlayer's struct"). Made and killed on each call, the second one found no memory for its weapons.
// His inputs are recorded each tick at the hook's input tick (after they became his interface: buttons, the stick's
// world yaw and level), in VergilFields' ring; the clone gets the entry `delay` ticks back. The stick is a world
// direction, so a delayed move still goes where he aimed. After a call or a recall it takes no input for kGrace ticks
// and then plays only what he did after them (the user, same day: "a grace period ... so the player can reposition").
// Its cost: kSummonMin of DT gauge to call it, kDrain a frame while it's out (defaults; the user hasn't set them). It's
// drawn as SE's rim-glow afterimage (uPlayerVergilVision's _v models: the character file's <clone> set, which the hook
// loads for a clone); its body and his don't push each other (the user: "should also not give it collision with Vergil").
#include "vergil.hpp"

#include <cmath>

namespace {

constexpr int kRing = 64;
constexpr uint32_t kDelay[4] = {0, 0, 15, 45};   // by mode: up none, right 0.25 s, left 0.75 s
constexpr float kTapWindow = 15.0f;
constexpr float kGrace = 30.0f;                         // ticks without input after a call / recall
constexpr float kSummonMin = 1000.0f, kDrain = 9.09f;   // DT gauge (+0x1F24)
constexpr float kSide = 100.0f;                         // cm beside him (his right)
// calling it standing (footwork): he plays the DT-off motion (action 34, motion 58, devil.cpp dt_action) and so does
// the clone (the user, 2026-12-06: "Vergil plays the DT off motion", "if idle, clone too"); the effects (same day: "on/off
// effect regardless of busy state", "recall gets the on effect too", the DT flash was "a lightning strike which is kinda
// off"): SE's DT-off burst for all three, placed where it shows / stood
constexpr int kActIntro = 34, kFxOn = 0x51, kFxOff = 0x51;
// interface: change the sword / the gun (getInterfaceBtnInfo), change target (the clone holds his target: dmc4_hook
// copies it, API 19; its own switch would leave it)
constexpr uint32_t kNoReplay = 0x80 | 0x100 | 0x20;
constexpr uint32_t kPadUp = 0x10, kPadRight = 0x20, kPadDown = 0x40, kPadLeft = 0x80;   // raw pad (+0x1378 trg)

// the four modes' presses: his character file's actions (dmc4_hook sdk/Bindings, API 18: bindable on the key-config
// screens, defaults the d-pad and keys 1-4), else the raw d-pad (an older hook)
struct Presses { bool near, shrt, away, lng; };
Presses presses(void* pl) {
    if (api->version >= 18) {
        static const char* const kIds[4] = {"doppel_near", "doppel_short", "doppel_away", "doppel_long"};
        bool on[4] = {};
        for (int i = 0; i < 4; ++i) {
            const int k = api->players->action_index(pl, kIds[i]);
            on[i] = k >= 0 && api->players->action_trg(pl, k);
        }
        return {on[0], on[1], on[2], on[3]};
    }
    const uint32_t trg = at<uint32_t>(pl, 0x1378);   // cPeripheral mPadBtnTrg
    return {(trg & kPadUp) != 0, (trg & kPadRight) != 0, (trg & kPadDown) != 0, (trg & kPadLeft) != 0};
}

// on the clone itself, following it, so the effect's joint-parented records sit on its bones (a placed effect,
// setEffectStayQuat, drops the joints: everything showed at its feet, the user 2026-12-07); the group by its form
void burst(void* clone, int fx) { player_fx_reg(clone, fx, -1); }

void beside(void* pl, float pos[3], float* yaw) {
    const float* p = &at<float>(pl, pf::kPos);
    *yaw = at<float>(pl, pf::kRotNow);
    // his right: +x of his facing (game yaw: atan2(x, z))
    pos[0] = p[0] - std::cos(*yaw) * kSide;
    pos[1] = p[1];
    pos[2] = p[2] + std::sin(*yaw) * kSide;
}

void place(void* c, const float pos[3], float yaw) {
    float* cp = &at<float>(c, pf::kPos);
    cp[0] = pos[0]; cp[1] = pos[1]; cp[2] = pos[2];
    at<float>(c, pf::kRotTarget) = yaw;
    at<float>(c, pf::kRotNow) = yaw;
}

// the clone's held weapon = his (cWeaponCtrl's short list, stepped: there's no "set")
bool give_weapon(void* clone, int want) {
    for (int i = 0; i < 4; ++i) {
        const int have = api->weapons->short_id(clone);
        if (have < 0) return false;   // its weapons aren't made yet
        if (have == want) return true;
        api->weapons->change_short(clone, 1);
    }
    return api->weapons->short_id(clone) == want;
}

// a grace after a call / recall: no input now, and later only what he does after it
void start_grace(VergilFields* f) { f->dg_grace = kGrace; }

} // namespace

bool is_clone(void* pl) { return api->version >= 17 && api->players->clone_owner(pl) != nullptr; }

// a clone put away by its owner (doppel_update hides it; weapons.cpp hides its swords)
bool clone_hidden(void* pl) {
    void* owner = api->version >= 17 ? api->players->clone_owner(pl) : nullptr;
    const VergilFields* o = owner ? fields_of(owner) : nullptr;
    return o && o->dg_clone == pl && !o->dg_mode;
}

// the hook's input tick (every player and clone, after the inputs became the interface)
void doppel_input(void* pl, void*) {
    VergilFields* f = fields_of(pl);
    if (!f) return;
    if (void* owner = api->players->clone_owner(pl)) {   // a clone: his entry `delay` ticks back
        VergilFields* o = fields_of(owner);
        VergilFields::DgInput e{}, p{};
        // nothing while put away, in a grace, or in its entrance (the motion plays out)
        if (o && o->dg_clone == pl && o->dg_mode && o->dg_grace <= 0.0f && at<int>(pl, pf::kAction) != kActIntro) {
            const uint32_t d = kDelay[o->dg_mode < 4 ? o->dg_mode : 0];
            if (o->dg_count >= d + 1 && o->dg_count - 1 - d >= o->dg_start)   // entry count - 1 - d, if allowed
                e = o->dg_hist[(o->dg_head + kRing - 1 - d) % kRing];
            if (o->dg_count >= d + 2 && o->dg_count - 2 - d >= o->dg_start)
                p = o->dg_hist[(o->dg_head + kRing - 2 - d) % kRing];
        }
        // not his weapon changes: it keeps the weapon it was given (re-pressing its mode gives it his again)
        e.on &= ~kNoReplay;
        p.on &= ~kNoReplay;
        at<uint32_t>(pl, 0x140C) = e.on;
        at<uint32_t>(pl, 0x1410) = e.on & ~p.on;
        at<uint32_t>(pl, 0x1414) = p.on & ~e.on;
        at<uint32_t>(pl, 0x1418) = e.on;
        at<uint32_t>(pl, 0x141C) = e.level;
        at<float>(pl, 0x1420) = e.yaw;
        at<uint32_t>(pl, 0x1424) = e.dgtl;
        at<uint32_t>(pl, 0x1428) = e.dgtl & ~p.dgtl;
        at<uint32_t>(pl, 0x142C) = p.dgtl & ~e.dgtl;
        return;
    }
    VergilFields::DgInput& e = f->dg_hist[f->dg_head];   // his own: recorded
    e.on = at<uint32_t>(pl, 0x140C);
    e.yaw = at<float>(pl, 0x1420);
    e.level = static_cast<uint8_t>(at<uint32_t>(pl, 0x141C));
    e.dgtl = static_cast<uint8_t>(at<uint32_t>(pl, 0x1424));
    f->dg_head = static_cast<uint16_t>((f->dg_head + 1) % kRing);
    ++f->dg_count;
}

// each tick (slot 146), his own: making it, the d-pad, the grace, the gauge, its weapon, form, visibility
void doppel_update(void* pl, VergilFields* f) {
    if (api->version < 17 || is_clone(pl)) return;
    if (f->dg_clone && !api->players->clone_alive(f->dg_clone)) f->dg_clone = nullptr, f->dg_mode = 0;
    if (!f->dg_clone && !f->dg_made) {   // his first tick in the room: made once, put away
        f->dg_made = 1;
        float pos[3], yaw;
        beside(pl, pos, &yaw);
        f->dg_clone = api->players->clone_spawn(pl, pos, yaw);
        f->dg_mode = 0;
    }
    void* c = f->dg_clone;
    if (!c) return;
    const float dt = delta(pl);
    f->dg_tap_timer = f->dg_tap_timer > dt ? f->dg_tap_timer - dt : 0.0f;
    if (f->dg_grace > 0.0f) {
        f->dg_grace -= dt;
        f->dg_start = f->dg_count;   // what he does in the grace isn't played later
    }
    const Presses in = presses(pl);
    const uint8_t dir = in.near ? 1 : in.shrt ? 2 : in.lng ? 3 : 0;
    float& gauge = at<float>(pl, 0x1F24);
    if (in.away && f->dg_mode) {   // put away, a burst where it stood
        burst(c, kFxOff);
        f->dg_mode = 0;
    } else if (dir && f->dg_mode && dir == f->dg_mode && f->dg_tap_timer > 0.0f) {   // double tap: back beside him
        float pos[3], yaw;
        beside(pl, pos, &yaw);
        place(c, pos, yaw);
        burst(c, kFxOn);
        start_grace(f);
        f->dg_tap_timer = 0.0f;
    } else if (dir && !f->dg_mode) {   // called: beside him, a burst whatever he's doing
        if (gauge >= kSummonMin) {
            float pos[3], yaw;
            beside(pl, pos, &yaw);
            place(c, pos, yaw);
            api->players->set_action_footwork(c, 0.0f, 1);
            burst(c, kFxOn);
            if (at<int>(pl, pf::kAction) == 1) {   // standing: both play the DT-off motion
                api->players->set_action(pl, kActIntro);
                api->players->set_action(c, kActIntro);
            }
            f->dg_mode = dir;
            f->dg_weapon_pending = 1;
            f->dg_tap_timer = kTapWindow;
            start_grace(f);
        }
    } else if (dir) {   // the same mode again: his weapon; another: that delay
        if (kDelay[dir] > kDelay[f->dg_mode]) {   // nothing it already played comes again
            const uint32_t played = f->dg_count > kDelay[f->dg_mode] ? f->dg_count - kDelay[f->dg_mode] : 0;
            if (played > f->dg_start) f->dg_start = played;
        }
        if (dir == f->dg_mode) f->dg_weapon_pending = 1;
        f->dg_mode = dir;
        f->dg_tap_timer = kTapWindow;
    }
    if (f->dg_mode) {
        gauge -= kDrain * dt;
        if (gauge <= 0.0f) {
            gauge = 0.0f;
            burst(c, kFxOff);
            f->dg_mode = 0;
        }
    }
    // shown only while out (cUnit +4 bit 11, UATTR_DRAW; its swords: weapons.cpp clone_hidden)
    uint32_t& attr = at<uint32_t>(c, 4);
    attr = f->dg_mode ? (attr | 0x800u) : (attr & ~0x800u);
    // its body and his don't push each other: the hook's push-pair rule for a clone and its owner (CoopPvp push_blocked;
    // a zero push-capsule radius sank it 50 cm into the floor, the capsule also keeps a body on the ground)
    if (f->dg_weapon_pending && api->weapons && give_weapon(c, held_weapon(pl))) f->dg_weapon_pending = 0;
    if (VergilFields* cf = fields_of(c)) {   // his form, no change of its own (it doesn't trigger DT itself)
        if (cf->dt_type != f->dt_type && api->players->set_form(c, f->dt_type)) cf->dt_type = cf->dt_req = f->dt_type;
        cf->dt_wings = f->dt_wings;
    }
}
