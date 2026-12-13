// doppel.cpp: his Doppelganger (V6.2; ours, DMC5 Vergil's: the user 2026-12-06; SE Vergil has none). A clone of his
// class (dmc4_hook clones: off the main player, invincible) plays his inputs back after a delay set by the d-pad:
//   up = with him (one tick behind), right = a short delay, left = a long one, down = it goes;
//   another direction while it's out sets that delay (its weapon stays); the same one again gives it his held weapon
//   (the user, 2026-12-07: "clone should only change weapon on re-press of the same mode, not every mode change");
//   a second press of the same direction within kTapWindow brings it back beside him.
// Like Nero's stand (uPlNeroDevil, made in uPlayerNero::setup and kept in his struct): the clone is made once, on his
// first tick in a room, and lives as long as he does; putting it away hides it (not drawn, swords hidden, no input, no
// drain) and stops what it was doing (its attack, its shells), calling it shows it beside him (the user, 2026-12-07: "do
// it like Nero's uPlNeroDevil, an uActor within the uPlayer's struct"). Made and killed on each call, the second one
// found no memory for its weapons. He takes it with him when he goes (doppel_destroy: the hook doesn't).
// His inputs are recorded each tick at the hook's input tick (after they became his interface: buttons, the stick's
// world yaw and level), in VergilFields' ring; the clone gets the entry `delay` ticks back. The stick is a world
// direction, so a delayed move still goes where he aimed. After a call or a recall it takes no input for kGrace ticks
// and then plays only what he did after them (the user, same day: "a grace period ... so the player can reposition").
// Its cost: kSummonMin of DT gauge to call it, kDrain a frame while it's out (defaults; the user hasn't set them). It's
// drawn as SE's rim-glow afterimage (uPlayerVergilVision's _v models: the character file's <clone> set, which the hook
// loads for a clone). Its body and his don't push each other (the user: "should also not give it collision with
// Vergil"): the hook's push-pair rule for a clone and its owner (CoopPvp push_blocked); a zero push-capsule radius sank
// it 50 cm into the floor, the capsule also keeps a body on the ground.
#include "vergil.hpp"

#include <atomic>
#include <cmath>

namespace {

constexpr int kRing = 64;
// by mode: up none, right 0.25 s, left 0.75 s: the ring entries back from the newest one of last tick, so every mode
// is one tick later than this (see doppel_input: the clone never reads the tick he is recording now)
constexpr uint32_t kDelay[4] = {0, 0, 15, 45};
constexpr float kTapWindow = 15.0f;
constexpr float kGrace = 30.0f;                         // ticks without input after a call / recall
constexpr float kSummonMin = 1000.0f, kDrain = 9.09f;   // DT gauge (pf::kDtGauge)
constexpr float kSide = 100.0f;                         // cm beside him (his right)
// calling it standing (footwork): he plays the DT-off motion (action 34, motion 58, devil.cpp dt_action) and so does
// the clone (the user, 2026-12-06: "Vergil plays the DT off motion", "if idle, clone too"); the effects (same day: "on/off
// effect regardless of busy state", "recall gets the on effect too", the DT flash was "a lightning strike which is kinda
// off"): SE's DT-off burst (list 0x39 #0x51, ec130_41v2) for the call, the recall and putting it away, where it shows /
// stood
constexpr int kActIntro = 34, kFxBurst = 0x51;
constexpr uint32_t kBtnChangeTarget = 0x20;   // the interface's change-target button
// not played back: change the sword / the gun (getInterfaceBtnInfo), change target (the clone holds his target:
// dmc4_hook copies it, API 19; its own switch would leave it)
constexpr uint32_t kNoReplay = kBtnSwordChange | kBtnGunChange | kBtnChangeTarget;

// the four modes' presses: his character file's actions (dmc4_hook sdk/Bindings: bindable on the key-config screens,
// defaults the d-pad and keys 1-4)
struct Presses { bool near, shrt, away, lng; };
Presses presses(void* player) {
    static const char* const kIds[4] = {"doppel_near", "doppel_short", "doppel_away", "doppel_long"};
    bool on[4] = {};
    for (int index = 0; index < 4; ++index) {
        const int action = api->players->action_index(player, kIds[index]);
        on[index] = action >= 0 && api->players->action_trg(player, action);
    }
    return {on[0], on[1], on[2], on[3]};
}

// on the clone itself, following it, so the effect's joint-parented records sit on its bones (a placed effect,
// setEffectStayQuat, drops the joints: everything showed at its feet, the user 2026-12-07); the group by its form
void burst(void* clone) { player_fx_reg(clone, kFxBurst, -1); }

void beside(void* player, float pos[3], float* yaw) {
    const float* position = unit_pos(player);
    *yaw = at<float>(player, pf::kRotNow);
    // his right: +x of his facing (game yaw: atan2(x, z))
    pos[0] = position[0] - std::cos(*yaw) * kSide;
    pos[1] = position[1];
    pos[2] = position[2] + std::sin(*yaw) * kSide;
}

void place(void* clone, const float pos[3], float yaw) {
    float* clone_pos = &at<float>(clone, pf::kPos);
    clone_pos[0] = pos[0]; clone_pos[1] = pos[1]; clone_pos[2] = pos[2];
    face(clone, yaw);
}

// the clone's held weapon = his (cWeaponCtrl's short list, stepped: there's no "set")
bool give_weapon(void* clone, int want) {
    for (int step = 0; step < 4; ++step) {
        const int have = api->weapons->short_id(clone);
        if (have < 0) return false;   // its weapons aren't made yet
        if (have == want) return true;
        api->weapons->change_short(clone, 1);
    }
    return api->weapons->short_id(clone) == want;
}

// a grace after a call / recall: no input now, and later only what he does after it
void start_grace(VergilFields* fields) { fields->dg_grace = kGrace; }

// this tick's stamp for the ring's entries (the frame counter moves between ticks, outside every unit's move)
uint16_t this_tick() { return static_cast<uint16_t>(api->frame_count()); }

// The ring is written by his input tick and read by the clone's, and player units move as parallel jobs (sUnit::move
// 0x8DC290; devil.cpp dt_update), so the clone may read while he writes. It reads only entries he finished before this
// tick: the entry count is read once, and the newest entry is left out when it carries this tick's stamp (he recorded
// it already, this tick). He writes an entry, then its stamp, then the count (the fences keep that order), so every
// entry under the count read is complete, and none is overwritten while it is read (he writes at the count, and the
// longest delay reads 47 entries behind it). The result doesn't depend on which of the two moved first: mode up plays
// last tick's input (one tick later than before), the delayed modes kDelay + 1 ticks back.
uint32_t finished_entries(const VergilFields* owner_fields) {
    const uint32_t count = *static_cast<const volatile uint32_t*>(&owner_fields->dg_count);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (!count) return 0;
    return owner_fields->dg_hist[(count - 1) % kRing].tick == this_tick() ? count - 1 : count;
}

// the clone's own tick (slot 146): shown only while out; put away (a d-pad press, or the gauge ran out), its running
// attack ends (its hit groups with it) and so do its shells (a Circle lasts up to 1980 frames, Rain and Assault fly on),
// which would go on hitting from something not drawn. On its own tick: its move job is the one reading its state.
void clone_tick(void* clone) {
    const VergilFields* owner_fields = fields_of(api->players->clone_owner(clone));
    const bool away = !owner_fields || owner_fields->dg_clone != clone || !owner_fields->dg_mode;
    if (away && !hidden_for(clone, kHidePutAway)) {
        api->players->set_action_footwork(clone, 0.0f, 1);
        dmc4_shell shells[64];
        const int shell_count = api->shells->list(-1, clone, shells, 64);
        for (int index = 0; index < shell_count && index < 64; ++index) api->shells->end(shells[index]);
    }
    set_hidden(clone, kHidePutAway, away);
    // put away it stays with its owner, still: placed beside him on his first tick in a room, it could stand past a ledge
    // (Bloody Palace's arena edge) and fell for good (y -21000, netplay runs 2026-12-13); a call places it beside him
    void* owner = api->players->clone_owner(clone);
    if (away && owner) {
        const float* owner_pos = unit_pos(owner);
        float* clone_pos = &at<float>(clone, pf::kPos);
        for (int axis = 0; axis < 3; ++axis) clone_pos[axis] = owner_pos[axis];
        const float still[3] = {0.0f, 0.0f, 0.0f};
        api->game->actor_velocity(clone, still, nullptr);
    }
}

} // namespace

bool is_clone(void* pl) { return api->players->clone_owner(pl) != nullptr; }

// a clone put away by its owner (clone_tick hides it; weapons.cpp hides its swords)
bool clone_hidden(void* pl) { return hidden_for(pl, kHidePutAway); }

// the hook's input tick (every player and clone, after the inputs became the interface)
void doppel_input(void* pl, void*) {
    VergilFields* fields = fields_of(pl);
    if (!fields) return;
    if (void* owner = api->players->clone_owner(pl)) {   // a clone: his entry `delay` ticks back
        const VergilFields* owner_fields = fields_of(owner);
        VergilFields::DgInput now{}, before{};
        // nothing while put away, in a grace, or in its entrance (the motion plays out)
        if (owner_fields && owner_fields->dg_clone == pl && owner_fields->dg_mode && owner_fields->dg_grace <= 0.0f &&
            !in_action(pl, kActIntro)) {
            const uint32_t delay = kDelay[owner_fields->dg_mode < 4 ? owner_fields->dg_mode : 0];
            const uint32_t finished = finished_entries(owner_fields);
            // entry finished - 1 - delay (and the one before it, for the presses / releases), if allowed
            if (finished >= delay + 1 && finished - 1 - delay >= owner_fields->dg_start)
                now = owner_fields->dg_hist[(finished - 1 - delay) % kRing];
            if (finished >= delay + 2 && finished - 2 - delay >= owner_fields->dg_start)
                before = owner_fields->dg_hist[(finished - 2 - delay) % kRing];
        }
        // not his weapon changes: it keeps the weapon it was given (re-pressing its mode gives it his again)
        now.on &= ~kNoReplay;
        before.on &= ~kNoReplay;
        at<uint32_t>(pl, pf::kBtnOn) = now.on;
        at<uint32_t>(pl, pf::kBtnTrg) = now.on & ~before.on;
        at<uint32_t>(pl, pf::kBtnRel) = before.on & ~now.on;
        at<uint32_t>(pl, pf::kBtnOnOld) = now.on;
        at<uint32_t>(pl, pf::kStickLevel) = now.level;
        at<float>(pl, pf::kStickYaw) = now.yaw;
        at<uint32_t>(pl, pf::kStickDir) = now.dgtl;
        at<uint32_t>(pl, pf::kStickTrg) = now.dgtl & ~before.dgtl;
        at<uint32_t>(pl, pf::kStickRel) = before.dgtl & ~now.dgtl;
        return;
    }
    // his own: recorded at the count (see finished_entries for the order)
    VergilFields::DgInput& entry = fields->dg_hist[fields->dg_count % kRing];
    entry.on = at<uint32_t>(pl, pf::kBtnOn);
    entry.yaw = at<float>(pl, pf::kStickYaw);
    entry.level = static_cast<uint8_t>(at<uint32_t>(pl, pf::kStickLevel));
    entry.dgtl = static_cast<uint8_t>(at<uint32_t>(pl, pf::kStickDir));
    entry.tick = this_tick();
    std::atomic_thread_fence(std::memory_order_release);
    *static_cast<volatile uint32_t*>(&fields->dg_count) = fields->dg_count + 1;
}

// each tick (slot 146): his own (making it, the d-pad, the grace, the gauge, its weapon); a clone's own (clone_tick)
void doppel_update(void* pl, VergilFields* f) {
    if (is_clone(pl)) {
        clone_tick(pl);
        return;
    }
    if (f->dg_clone && !api->players->clone_alive(f->dg_clone)) f->dg_clone = nullptr, f->dg_mode = 0;
    if (!f->dg_clone && !f->dg_made) {   // his first tick in the room: made once, put away
        f->dg_made = 1;
        float pos[3], yaw;
        beside(pl, pos, &yaw);
        f->dg_clone = api->players->clone_spawn(pl, pos, yaw);
        f->dg_mode = 0;
        // hidden from the start (it isn't moving yet: its own ticks keep it so from now on)
        if (f->dg_clone) set_hidden(f->dg_clone, kHidePutAway, true);
    }
    void* clone = f->dg_clone;
    if (!clone) return;
    const float dt = delta(pl);
    f->dg_tap_timer = f->dg_tap_timer > dt ? f->dg_tap_timer - dt : 0.0f;
    if (f->dg_grace > 0.0f) {
        f->dg_grace -= dt;
        f->dg_start = f->dg_count;   // what he does in the grace isn't played later
    }
    const Presses press = presses(pl);
    const uint8_t mode = press.near ? 1 : press.shrt ? 2 : press.lng ? 3 : 0;
    float& dt_gauge = at<float>(pl, pf::kDtGauge);
    if (press.away && f->dg_mode) {   // put away, a burst where it stood (clone_tick stops it and hides it)
        burst(clone);
        f->dg_mode = 0;
    } else if (mode && f->dg_mode && mode == f->dg_mode && f->dg_tap_timer > 0.0f) {   // double tap: back beside him
        float pos[3], yaw;
        beside(pl, pos, &yaw);
        place(clone, pos, yaw);
        burst(clone);
        start_grace(f);
        f->dg_tap_timer = 0.0f;
    } else if (mode && !f->dg_mode) {   // called: beside him, a burst whatever he's doing
        if (dt_gauge >= kSummonMin) {
            float pos[3], yaw;
            beside(pl, pos, &yaw);
            place(clone, pos, yaw);
            api->players->set_action_footwork(clone, 0.0f, 1);
            burst(clone);
            if (in_action(pl, kActFootwork)) {   // standing: both play the DT-off motion
                api->players->set_action(pl, kActIntro);
                api->players->set_action(clone, kActIntro);
            }
            f->dg_mode = mode;
            f->dg_weapon_pending = 1;
            f->dg_tap_timer = kTapWindow;
            start_grace(f);
        }
    } else if (mode) {   // the same mode again: his weapon; another: that delay
        if (kDelay[mode] > kDelay[f->dg_mode]) {   // nothing it already played comes again
            // it has played up to entry count - 2 - delay (it reads last tick's entries: finished_entries)
            const uint32_t played = f->dg_count > kDelay[f->dg_mode] + 1 ? f->dg_count - 1 - kDelay[f->dg_mode] : 0;
            if (played > f->dg_start) f->dg_start = played;
        }
        if (mode == f->dg_mode) f->dg_weapon_pending = 1;
        f->dg_mode = mode;
        f->dg_tap_timer = kTapWindow;
    }
    if (f->dg_mode) {
        dt_gauge -= kDrain * dt;
        if (dt_gauge <= 0.0f) {   // the gauge ran out: put away (clone_tick)
            dt_gauge = 0.0f;
            burst(clone);
            f->dg_mode = 0;
        }
    }
    if (f->dg_weapon_pending && api->weapons && give_weapon(clone, held_weapon(pl))) f->dg_weapon_pending = 0;
    // its form follows his on its own tick (devil.cpp dt_update): a set_form from here raced its move job
}

// plugin.cpp destroy: his Doppelganger goes with him. The hook keeps a clone whose owner is gone (sdk/Clones.cpp has no
// owner rule: only a room change or its kill removes it), and its clone_owner would point at the freed player.
// clone_alive only reads the clone once it's found in the player move line.
void doppel_destroy(VergilFields* fields) {
    if (!fields->dg_clone) return;
    if (api->players->clone_alive(fields->dg_clone)) api->players->clone_despawn(fields->dg_clone);
    fields->dg_clone = nullptr;
    fields->dg_mode = 0;
}

// his follow camera keeps the Doppelganger in view while it's out (the hook's camera focus, API 28; ours, the user
// 2026-12-13: "zoom out so you can see the enemy, doppel and the player", panning dropped): the camera backs off until
// the clone and the enemy his lock-on holds are in view. Read from game state only: the camera's update is a simulated
// step under netplay
constexpr float kBodyMiddle = 100.0f;      // cm above the feet: where a body is framed
constexpr float kFrameEnemyWithin = 2500.0f;   // cm: a lock-on target farther than this isn't framed
int doppel_camera_focus(void* player, float* points, int max, void*) {
    const VergilFields* fields = fields_of(player);
    if (max < 1 || !fields || !fields->dg_mode || !fields->dg_clone || !api->players->clone_alive(fields->dg_clone)) return 0;
    const float* clone_position = unit_pos(fields->dg_clone);
    points[0] = clone_position[0];
    points[1] = clone_position[1] + kBodyMiddle;
    points[2] = clone_position[2];
    points[3] = 1.0f;
    void* enemy = max >= 2 ? api->players->lockon_current(player, nullptr) : nullptr;
    if (!enemy) return 1;
    // the enemy's own position (its unit): the lock-on point gave the camera a far point with all three together
    const float* enemy_position = unit_pos(enemy);
    const float* player_position = unit_pos(player);
    const float apart_x = enemy_position[0] - player_position[0], apart_z = enemy_position[2] - player_position[2];
    if (apart_x * apart_x + apart_z * apart_z > kFrameEnemyWithin * kFrameEnemyWithin) return 1;
    points[4] = enemy_position[0];
    points[5] = enemy_position[1] + kBodyMiddle;
    points[6] = enemy_position[2];
    points[7] = 1.0f;
    return 2;
}
