// weapons.cpp: his weapons as real game weapons (V5.1; dmc4_hook api->weapons, version 16, sdk/PlayerWeapons).
// SE uPlayerVergil::setupWeapon 0x4F44C0 makes four uPlWeapons: Yamato 0xA, Beowulf 0xB, Force Edge 0xC (short, change
// order {Yamato, Force Edge, Beowulf}: shortWeaponChangeTbl 0x12439E8) and the summoned-sword dummy uPlWpVergilGenEiSword
// 0xD (the long weapon: its pose is the lock-on stance). The character file's <weapons> lists them; the hook makes the
// objects and the game switches them. Here: the classes, what each shows, the stance, the switch buttons and rules.
#include "vergil.hpp"

namespace {

// his body's part masks (uModel::mPartsDisp[0]; SE setBeowulfParts 0x4F7DD0): with Beowulf parts 11-14 (the gauntlets /
// greaves) on and 0 / 7 / 15 off, otherwise the reverse
constexpr uint32_t kBodyPartsHuman = 0x87FFu, kBodyPartsBeowulf = 0x7F7Eu;

// Force Edge's model (wp043) on its weapon object: spawned on first use and again after a room change
struct FeFields {
    void* model;
    uint32_t parts;   // its part mask when shown (mPartsDisp[0] as loaded)
    uint32_t pad[2];
};

void fe_destroy(void*, void* fields_memory, void*) {
    auto* fields = static_cast<FeFields*>(fields_memory);
    if (fields->model && api->weapons->model_owner(fields->model)) api->weapons->remove_model(fields->model);
    fields->model = nullptr;
}

bool weapons_api() { return api->weapons != nullptr; }

FeFields* force_edge_fields(void* player) {
    void* weapon = api->weapons->of(player, wp::kForceEdge);
    return static_cast<FeFields*>(weapon ? api->weapons->fields(weapon) : nullptr);
}

// SE uPlWpVergilForceEdge::update 0x524380: on constJointTbl[getShortWeaponConstNo()] = {152, 150, 151}[page 0 bits
// 27-28] (back, right hand, hip: a guess from the motions), drawn while held (SE: enabled, plus a thrown Round Trip)
void place_force_edge(void* pl, bool shown) {
    FeFields* fields = force_edge_fields(pl);
    if (!fields) return;
    if (!fields->model || api->weapons->model_owner(fields->model) != pl) {
        if (!shown) return;   // made when first held
        fields->model = api->weapons->attach_model(pl, is_clone(pl) ? wp::kForceEdgeVisionModel : wp::kForceEdgeModel, 152);
        if (!fields->model) return;
        fields->parts = api->weapons->model_parts(fields->model);
        if (!fields->parts) fields->parts = 0xFFFFFFFFu;
    }
    static const int kJoint[4] = {152, 150, 151, 152};
    const uint32_t joint_index = api->players->motion_seq(pl, 0, 27, 2);
    api->weapons->model_parent(fields->model, pl, kJoint[joint_index & 3]);
    api->weapons->set_model_parts(fields->model, shown ? fields->parts : 0);
}

// the Yamato's two models (the hook's <weapon> blade and sheath): hidden while Beowulf is held (SE
// setupShortWeaponChange disables it then), else as their own parts mask
void show_yamato(void* pl, VergilFields* fields, bool shown) {
    for (int index = 0; index < 2; ++index) {
        void* model = api->players->own_weapon_model(pl, index);
        if (!model) continue;
        const uint32_t now = api->weapons->model_parts(model);
        if (!shown && now) {
            fields->yamato_parts[index] = now;
            api->weapons->set_model_parts(model, 0);
        } else if (shown && !now) {
            api->weapons->set_model_parts(model, fields->yamato_parts[index] ? fields->yamato_parts[index] : 0xFFFFFFFFu);
        }
    }
}

// the motions the shared code asks for by fixed numbers that SE picks by weapon (below)
bool weapon_dependent(uint32_t motion) { return motion <= 3 || motion == 0x9F || motion == 0xA0 || motion == 0x202; }

// SE: a change's new motions start at the next request of each (setupShortWeaponChange only clears
// mIsFootwalkChange); DX9's shared code asks again only on a state change, so the playing one is asked again: the
// controller's request flag with its own attribute and speed, as requestSetMotion leaves them (mMotionCtrl[0] +0x2894
// the body, [4] +0x2984 the coat; mIsMotionSetReq +4, mMotionNo +0x14, mInterpolateTime +0x1C)
// The battle idle (slot 106's 0x200 / 0x300 / 0x400: setActionFootwork asks it instead of 0 while sMediator::isBattle)
// is asked again as the new weapon's (the user, 2026-12-07: "weapon poses don't switch on weapon change").
constexpr uintptr_t kMotionCtrlBody = 0x2894, kMotionCtrlCoat = 0x2984;
constexpr uintptr_t kCtrlSetRequest = 4, kCtrlMotionNo = 0x14, kCtrlInterpolate = 0x1C;
bool stance_motion(uint32_t motion) { return motion == 0x200 || motion == 0x300 || motion == 0x400; }
void replay_weapon_motion(void* pl) {
    for (const uintptr_t ctrl : {kMotionCtrlBody, kMotionCtrlCoat}) {
        if (ctrl == kMotionCtrlCoat && !at<void*>(pl, pf::kCoatModel)) continue;
        uint32_t& motion_no = at<uint32_t>(pl, ctrl + kCtrlMotionNo);
        if (stance_motion(motion_no & 0xFFFF))
            motion_no = (motion_no & 0xFFFF0000u) | static_cast<uint32_t>(battle_footwork_motion(pl));
        else if (!weapon_dependent(motion_no & 0xFFFF))
            continue;
        at<float>(pl, ctrl + kCtrlInterpolate) = 10.0f;
        at<uint8_t>(pl, ctrl + kCtrlSetRequest) = 1;
    }
}

// The weapon he's drawn with (ours, the user 2026-12-05: switching may happen on any tick, but "the weapon changed
// mid-swing" was what felt wrong): the held one, except during an attack (action 12), which keeps the weapon it started
// with until another attack starts; a MoveDef hand-off (attack ids 0x80+, the same move's next phase) keeps it too.
// Only the drawing follows it (the Yamato / Force Edge models, Beowulf's gauntlets): the rows, charges and stances
// follow the held weapon at once, so a press buffered during the old move starts the new weapon's move.
constexpr uint8_t kFirstHandOff = 0x80;
int display_weapon(void* pl, VergilFields* fields, int held) {
    const bool attack = in_action(pl, kActAttack);
    const uint8_t atck = attack ? static_cast<uint8_t>(at<uint32_t>(pl, pf::kAtckId) & 0xFF) : 0;
    if (!atck) {
        fields->disp_weapon = static_cast<int8_t>(held);
        fields->disp_atck = 0;
    } else if (atck != fields->disp_atck) {
        if (!(atck >= kFirstHandOff && fields->disp_atck)) fields->disp_weapon = static_cast<int8_t>(held);
        fields->disp_atck = atck;
    }
    return fields->disp_weapon;
}

// a change button's press waits as a request until the change's cooldown is over, then the change (the base's
// checkWeaponChange; the cooldown from pl_param +0xDC); step +1 = forward through {Yamato, Force Edge, Beowulf}, -1 back
void change_when_cool(void* player, uintptr_t cooldown_field, uintptr_t request_field, int step) {
    if (at<float>(player, cooldown_field) > 0.0f || at<uint8_t>(player, request_field) != 1) return;
    at<float>(player, cooldown_field) = pl_param(player, pf::kParamWeaponCool, 0.0f);
    at<uint8_t>(player, request_field) = 0;
    api->weapons->change_short(player, step);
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
    const uint32_t asked = motion & 0xFFFF;
    if (!weapon_dependent(asked) || !weapons_api()) return DMC4_MOTION_FILE;
    const int held = api->weapons->short_id(pl);
    const int grip = api->weapons->grip_id(pl);
    if (asked == 0) return held == wp::kForceEdge ? 0x419u : 0u;
    if (asked == 0x9F || asked == 0xA0) return held == wp::kForceEdge ? 1051u : asked;
    if (asked == 0x202) return grip == wp::kBeowulf ? 0x300u : grip == wp::kForceEdge ? 0x400u : 0x202u;
    if (asked == 1 && held == wp::kForceEdge) return 1050;
    if (grip == wp::kBeowulf || is_devil_trigger(pl, nullptr)) return asked;
    return 0x12A + asked;
}

int held_weapon(void* pl) {
    return weapons_api() ? api->weapons->short_id(pl) : wp::kYamato;
}

void register_weapons() {
    if (!weapons_api()) {
        api->log(self, DMC4_LOG_WARN, "dmc4_hook before API 16: no weapon objects (Yamato only)");
        return;
    }
    dmc4_weapon_class weapon_class{};
    weapon_class.size = sizeof weapon_class;
    weapon_class.name = "uPlWpVergilYamato";
    api->weapons->register_class(self, &weapon_class);
    weapon_class.name = "uPlWpVergilBeowulf";
    api->weapons->register_class(self, &weapon_class);
    weapon_class.name = "uPlWpVergilGenEiSword";
    api->weapons->register_class(self, &weapon_class);
    weapon_class.name = "uPlWpVergilForceEdge";
    weapon_class.fields_size = sizeof(FeFields);
    weapon_class.destroy = fe_destroy;
    api->weapons->register_class(self, &weapon_class);
}

// each tick from slot 146: the Yamato (SE uPlWpVergilYamato::update 0x525650: the playing motion's first event table,
// bits 10-11 = 2: the blade in his right hand (joint 150), 0 / 1 = in the sheath; bit 13: the sheath on joint 153, else
// on 151 (on his rig 151 = prop_l, a child of his left hand: his grip in every idle / walk / run block; 153 hangs off
// joint 13 at his hip; Albam-side, 2026-12-14); DT's devil sword is a part of the DT models, devil.cpp dt_body_parts), Force Edge, and
// what a change does (SE setupShortWeaponChange 0x4F84B0: the Judgement Cut's charge is dropped off the Yamato). They
// are drawn with display_weapon's weapon.
void place_weapons(void* pl, VergilFields* fields) {
    const uint32_t blade = api->players->motion_seq(pl, 0, 10, 2);
    const uint32_t sheath = api->players->motion_seq(pl, 0, 13, 1);
    api->players->own_weapon(pl, blade == 2 ? 150 : -1, sheath ? 153 : 151);
    if (!weapons_api()) return;
    const int held = api->weapons->short_id(pl);
    const int shown = display_weapon(pl, fields, held);
    const bool away = clone_hidden(pl);   // a Doppelganger put away (doppel.cpp): no swords either
    show_yamato(pl, fields, shown != wp::kBeowulf && !away);
    place_force_edge(pl, shown == wp::kForceEdge && !fields->rt_out && !away);   // not while Round Trip has it
    if (held != fields->held_prev) {
        if (held != wp::kYamato) ds_reset(fields);
        if (fields->held_prev) replay_weapon_motion(pl);   // not at his first tick
        fields->held_prev = held;
    }
}

// SE checkWeaponChange 0x4F8680 / isWeaponChange 0x4E57D0: the sword-change button goes forward through
// {Yamato, Force Edge, Beowulf} (the base's changeShortWeapon, after this), the gun-change button backward (here, with
// the gun change's request and cooldown: the base would cycle his one long weapon), with the base's cooldowns; SE's
// block in attacks / dodges / flips is lifted (below)
void weapon_change(void* pl) {
    if (!weapons_api()) return;
    uint32_t& trigger = at<uint32_t>(pl, pf::kBtnTrg);
    // SE blocks switching in actions 12 / 23 / 28 / 29 (attacks, dodges, flips: isWeaponChange); ours allows it anywhere,
    // as Dante's (the user, 2026-12-05: "too strict, can't do the jdc cancel tech"). The cooldowns stay
    if (trigger & kBtnGunChange) {
        at<uint8_t>(pl, pf::kChangeReqGun) = 1;
        trigger &= ~static_cast<uint32_t>(kBtnGunChange);
    }
    change_when_cool(pl, pf::kChangeCoolGun, pf::kChangeReqGun, -1);
}

// The switch on ticks the cancel gate (pf::kCancelGate) is off, from slot 146: the game runs checkBeforeAction (slot
// 147, the switch) only with it on. History (2026-12-05): added for Rapid Slash's dash into Over Drive, dropped as
// "overdone" (the drawn weapon changed mid-swing), back with display_weapon keeping the running attack's weapon drawn
// (the user's middle ground: "the switched-to weapon can still be charged ... while in the middle of a move from another
// weapon").
void weapon_change_gate_off(void* pl) {
    if (!weapons_api() || at<uint8_t>(pl, pf::kCancelGate) == 1) return;
    if (pressed(pl, kBtnSwordChange)) at<uint8_t>(pl, pf::kChangeReqShort) = 1;
    change_when_cool(pl, pf::kChangeCoolShort, pf::kChangeReqShort, 1);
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

// his body's parts with the drawn weapon (SE setBeowulfParts 0x4F7DD0, by the held one; ours by display_weapon)
uint32_t body_parts_for(void* pl) {
    const VergilFields* fields = fields_of(pl);
    // by the body the model shows (the hook's form), not his DT flag: a mask for the other body hides his arms
    const int shown_form = api->players->form(pl);
    const bool devil_body = shown_form >= 0 ? shown_form != 0 : fields && fields->dt_type;
    if (fields && devil_body) return dt_body_parts(pl, fields);   // the DT models' own parts (devil.cpp)
    const int shown = fields && fields->disp_weapon ? fields->disp_weapon : held_weapon(pl);
    return shown == wp::kBeowulf ? kBodyPartsBeowulf : kBodyPartsHuman;
}

// Force Edge's attached model (the effects on the sword hang on it, as SE's on uPlWpVergilForceEdge)
void* force_edge_model(void* pl) {
    if (!weapons_api()) return nullptr;
    const FeFields* fields = force_edge_fields(pl);
    return fields && fields->model && api->weapons->model_owner(fields->model) == pl ? fields->model : nullptr;
}
