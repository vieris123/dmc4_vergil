// weapons.cpp: his weapons as real game weapons (V5.1; dmc4_hook api->weapons, version 16, sdk/PlayerWeapons).
// SE uPlayerVergil::setupWeapon 0x4F44C0 makes four uPlWeapons: Yamato 0xA, Beowulf 0xB, Force Edge 0xC (short, change
// order {Yamato, Force Edge, Beowulf}: shortWeaponChangeTbl 0x12439E8) and the summoned-sword dummy uPlWpVergilGenEiSword
// 0xD (the long weapon: its pose is the lock-on stance). The character file's <weapons> lists them; the hook makes the
// objects and the game switches them. Here: the classes, what each shows, the stance, the switch buttons and rules.
#include "vergil.hpp"

namespace {

// Force Edge's model (wp043) on its weapon object: spawned on first use and again after a room change
struct FeFields {
    void* model;
    uint32_t parts;   // its part mask when shown (mPartsDisp[0] as loaded)
    uint32_t pad[2];
};

void fe_destroy(void*, void* f, void*) {
    auto* x = static_cast<FeFields*>(f);
    if (x->model && api->weapons->model_owner(x->model)) api->weapons->remove_model(x->model);
    x->model = nullptr;
}

bool weapons_api() { return api->version >= 16 && api->weapons; }

// SE uPlWpVergilForceEdge::update 0x524380: on constJointTbl[getShortWeaponConstNo()] = {152, 150, 151}[page 0 bits
// 27-28] (back, right hand, hip: a guess from the motions), drawn while held (SE: enabled, plus a thrown Round Trip: V5.2)
void place_force_edge(void* pl, bool shown) {
    void* w = api->weapons->of(pl, wp::kForceEdge);
    auto* x = static_cast<FeFields*>(w ? api->weapons->fields(w) : nullptr);
    if (!x) return;
    if (!x->model || api->weapons->model_owner(x->model) != pl) {
        if (!shown) return;   // made when first held
        x->model = api->weapons->attach_model(pl, is_clone(pl) ? wp::kForceEdgeVisionModel : wp::kForceEdgeModel, 152);
        if (!x->model) return;
        x->parts = api->weapons->model_parts(x->model);
        if (!x->parts) x->parts = 0xFFFFFFFFu;
    }
    static const int kJoint[4] = {152, 150, 151, 152};
    const uint32_t j = api->players->motion_seq(pl, 0, 27, 2);
    api->weapons->model_parent(x->model, pl, kJoint[j & 3]);
    api->weapons->set_model_parts(x->model, shown ? x->parts : 0);
}

// the Yamato's two models (the hook's <weapon> blade and sheath): hidden while Beowulf is held (SE
// setupShortWeaponChange disables it then), else as their own parts mask
void show_yamato(void* pl, VergilFields* f, bool shown) {
    for (int i = 0; i < 2; ++i) {
        void* m = api->players->own_weapon_model(pl, i);
        if (!m) continue;
        const uint32_t now = api->weapons->model_parts(m);
        if (!shown && now) { f->yamato_parts[i] = now; api->weapons->set_model_parts(m, 0); }
        else if (shown && !now) api->weapons->set_model_parts(m, f->yamato_parts[i] ? f->yamato_parts[i] : 0xFFFFFFFFu);
    }
}

bool devil_trigger(void* pl) {
    using Fn = bool(__fastcall*)(void*, void*);
    return reinterpret_cast<Fn>((*reinterpret_cast<uintptr_t**>(pl))[134])(pl, nullptr);   // isDevilTrigger
}

// the motions the shared code asks for by fixed numbers that SE picks by weapon (below)
bool weapon_dependent(uint32_t n) { return n <= 3 || n == 0x9F || n == 0xA0 || n == 0x202; }

// SE: a change's new motions start at the next request of each (setupShortWeaponChange only clears
// mIsFootwalkChange); DX9's shared code asks again only on a state change, so the playing one is asked again: the
// controller's request flag with its own attribute and speed, as requestSetMotion leaves them (mMotionCtrl[0] +0x2894
// the body, [4] +0x2984 the coat; mIsMotionSetReq +4, mMotionNo +0x14, mInterpolateTime +0x1C)
// The battle idle (slot 106's 0x200 / 0x300 / 0x400: setActionFootwork asks it instead of 0 while sMediator::isBattle)
// is asked again as the new weapon's (the user, 2026-12-07: "weapon poses don't switch on weapon change").
bool stance_motion(uint32_t n) { return n == 0x200 || n == 0x300 || n == 0x400; }
void replay_weapon_motion(void* pl) {
    for (const uintptr_t ctrl : {uintptr_t{0x2894}, uintptr_t{0x2984}}) {
        if (ctrl == 0x2984 && !at<void*>(pl, 0x20C4)) continue;   // mpCoatMdl
        uint32_t& no = at<uint32_t>(pl, ctrl + 0x14);
        if (stance_motion(no & 0xFFFF)) no = (no & 0xFFFF0000u) | static_cast<uint32_t>(battle_footwork_motion(pl));
        else if (!weapon_dependent(no & 0xFFFF)) continue;
        at<float>(pl, ctrl + 0x1C) = 10.0f;
        at<uint8_t>(pl, ctrl + 4) = 1;
    }
}

} // namespace

// the hook's class motion callback (API 16): which of his blocks plays when DX9's shared code asks for idle 0, walk 1,
// run 2, long run 3, the idle fidgets 0x9F / 0xA0 or the lock-on stance's neutral 0x202 (his pose table, slots.cpp),
// by the held weapon as SE's getters: getFootworkMotionNo 0x4EF4F0 (Force Edge 0x419), setFootworkMtn 0x4EF450 (the
// fidget: Force Edge 1051, else 159 / 160 at random), getWalkMotionNo 0x4EFAF0 (Force Edge 1050; DT / Beowulf
// 1; else 0x12B), getRunMotionNo / getRunLongMotionNo 0x4EFB30 / 0x4EFB60 (DT / Beowulf 2 / 3; else 0x12C / 0x12D),
// setPoseMotion 0x4EF5C0 (neutral: Beowulf 0x300, Force Edge 0x400). The layer keeps the asked number, so the shared
// code's comparisons hold. Without weapon objects the character file's <remap>s (the Yamato's walk and runs) decide.
uint32_t weapon_motion(void* pl, uint32_t motion, void*) {
    const uint32_t n = motion & 0xFFFF;
    if (!weapon_dependent(n) || !weapons_api()) return DMC4_MOTION_FILE;
    const int held = api->weapons->short_id(pl);
    const int grip = api->weapons->grip_id(pl);
    if (n == 0) return held == wp::kForceEdge ? 0x419u : 0u;
    if (n == 0x9F || n == 0xA0) return held == wp::kForceEdge ? 1051u : n;
    if (n == 0x202) return grip == wp::kBeowulf ? 0x300u : grip == wp::kForceEdge ? 0x400u : 0x202u;
    if (n == 1 && held == wp::kForceEdge) return 1050;
    if (grip == wp::kBeowulf || devil_trigger(pl)) return n;
    return 0x12A + n;
}

int held_weapon(void* pl) {
    return weapons_api() ? api->weapons->short_id(pl) : wp::kYamato;
}

void register_weapons() {
    if (!weapons_api()) {
        api->log(self, DMC4_LOG_WARN, "dmc4_hook before API 16: no weapon objects (Yamato only)");
        return;
    }
    dmc4_weapon_class c{};
    c.size = sizeof c;
    c.name = "uPlWpVergilYamato";
    api->weapons->register_class(self, &c);
    c.name = "uPlWpVergilBeowulf";
    api->weapons->register_class(self, &c);
    c.name = "uPlWpVergilGenEiSword";
    api->weapons->register_class(self, &c);
    c.name = "uPlWpVergilForceEdge";
    c.fields_size = sizeof(FeFields);
    c.destroy = fe_destroy;
    api->weapons->register_class(self, &c);
}

// each tick from slot 146: the Yamato (SE uPlWpVergilYamato::update 0x525650: the playing motion's first event table,
// bits 10-11 = 2: the blade in his right hand (joint 150), 0 / 1 = in the sheath; bit 13: the sheath in his left hand
// (153), else at the hip (151); DT's sword parts: V6), Force Edge, and what a change does (SE setupShortWeaponChange
// 0x4F84B0: the Judgement Cut's charge is dropped off the Yamato)
// The weapon he's drawn with (ours, the user 2026-12-05: switching may happen on any tick, but "the weapon changed
// mid-swing" was what felt wrong): the held one, except during an attack (action 12), which keeps the weapon it started
// with until another attack starts; a MoveDef hand-off (attack ids 0x80+, the same move's next phase) keeps it too.
// Only the drawing follows it (the Yamato / Force Edge models, Beowulf's gauntlets): the rows, charges and stances
// follow the held weapon at once, so a press buffered during the old move starts the new weapon's move.
int display_weapon(void* pl, VergilFields* f, int held) {
    const bool attack = at<int>(pl, pf::kAction) == 12;
    const uint8_t atck = attack ? static_cast<uint8_t>(at<uint32_t>(pl, pf::kAtckId) & 0xFF) : 0;
    if (!atck) {
        f->disp_weapon = static_cast<int8_t>(held);
        f->disp_atck = 0;
    } else if (atck != f->disp_atck) {
        if (!(atck >= 0x80 && f->disp_atck)) f->disp_weapon = static_cast<int8_t>(held);
        f->disp_atck = atck;
    }
    return f->disp_weapon;
}

void place_weapons(void* pl, VergilFields* f) {
    const uint32_t blade = api->players->motion_seq(pl, 0, 10, 2);
    const uint32_t sheath = api->players->motion_seq(pl, 0, 13, 1);
    api->players->own_weapon(pl, blade == 2 ? 150 : -1, sheath ? 153 : 151);
    if (!weapons_api()) return;
    const int held = api->weapons->short_id(pl);
    const int shown = display_weapon(pl, f, held);
    const bool away = clone_hidden(pl);   // a Doppelganger put away (doppel.cpp): no swords either
    show_yamato(pl, f, shown != wp::kBeowulf && !away);
    place_force_edge(pl, shown == wp::kForceEdge && !f->rt_out && !away);   // not while Round Trip has it
    if (held != f->held_prev) {
        if (held != wp::kYamato) ds_reset(f);
        if (f->held_prev) replay_weapon_motion(pl);   // not at his first tick
        f->held_prev = held;
    }
}

// SE checkWeaponChange 0x4F8680 / isWeaponChange 0x4E57D0: the sword-change button (0x80) goes forward through
// {Yamato, Force Edge, Beowulf} (the base's changeShortWeapon, after this), the gun-change button (0x100) backward (here:
// the base would cycle his one long weapon), with the base's cooldowns (+0x1E70 / +0x1E74, pl_param +0xDC); SE's block
// in attacks / dodges / flips is lifted (below)
void weapon_change(void* pl) {
    if (!weapons_api()) return;
    uint32_t& trg = at<uint32_t>(pl, pf::kBtnTrg);
    // SE blocks switching in actions 12 / 23 / 28 / 29 (attacks, dodges, flips: isWeaponChange); ours allows it anywhere,
    // as Dante's (the user, 2026-12-05: "too strict, can't do the jdc cancel tech"). The cooldowns stay
    if (trg & 0x100) { at<uint8_t>(pl, 0x1E79) = 1; trg &= ~0x100u; }
    if (at<float>(pl, 0x1E74) <= 0.0f && at<uint8_t>(pl, 0x1E79) == 1) {
        at<float>(pl, 0x1E74) = at<float>(at<void*>(pl, pf2::kPlParam), 0xDC);
        at<uint8_t>(pl, 0x1E79) = 0;
        api->weapons->change_short(pl, -1);
    }
}

// The switch on ticks the cancel gate (+0x1F50) is off, from slot 146: the game runs checkBeforeAction (slot 147, the
// switch) only with it on. History (2026-12-05): added for Rapid Slash's dash into Over Drive, dropped as "overdone"
// (the drawn weapon changed mid-swing), back with display_weapon keeping the running attack's weapon drawn (the user's
// middle ground: "the switched-to weapon can still be charged ... while in the middle of a move from another weapon").
void weapon_change_gate_off(void* pl) {
    if (!weapons_api() || at<uint8_t>(pl, pf::kCancelGate) == 1) return;
    if (at<uint32_t>(pl, pf::kBtnTrg) & 0x80) at<uint8_t>(pl, 0x1E78) = 1;
    if (at<float>(pl, 0x1E70) <= 0.0f && at<uint8_t>(pl, 0x1E78) == 1) {
        at<float>(pl, 0x1E70) = at<float>(at<void*>(pl, pf2::kPlParam), 0xDC);
        at<uint8_t>(pl, 0x1E78) = 0;
        api->weapons->change_short(pl, 1);
    }
    weapon_change(pl);
}

// 106 getBattleFootworkMotionNo (SE 173): by the held weapon, 0x200 Yamato / 0x300 Beowulf / 0x400 Force Edge
int battle_footwork_motion(void* pl) {
    switch (held_weapon(pl)) {
    case wp::kBeowulf: return 0x300;
    case wp::kForceEdge: return 0x400;
    default: return 0x200;
    }
}

// his body's parts with the drawn weapon (SE setBeowulfParts 0x4F7DD0, by the held one; ours by display_weapon): Beowulf
// = parts 11-14 (the gauntlets / greaves) on, 0 / 7 / 15 off; else the reverse
uint32_t body_parts_for(void* pl) {
    const VergilFields* f = fields_of(pl);
    if (f && f->dt_type) return dt_body_parts(pl, f);   // the DT models' own parts (devil.cpp)
    const int shown = f && f->disp_weapon ? f->disp_weapon : held_weapon(pl);
    return shown == wp::kBeowulf ? 0x7F7Eu : 0x87FFu;
}

// Force Edge's attached model (the effects on the sword hang on it, as SE's on uPlWpVergilForceEdge)
void* force_edge_model(void* pl) {
    if (!weapons_api()) return nullptr;
    void* w = api->weapons->of(pl, wp::kForceEdge);
    auto* x = static_cast<FeFields*>(w ? api->weapons->fields(w) : nullptr);
    return x && x->model && api->weapons->model_owner(x->model) == pl ? x->model : nullptr;
}
