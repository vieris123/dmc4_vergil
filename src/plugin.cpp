// plugin.cpp: Special Edition Vergil as a player class (Vibed/Vergil/README.md): registration, setting, panel.
#include "vergil.hpp"
#include "imgui.h"

const dmc4_api* api;
dmc4_plugin* self;
int character = -1;

static bool play = false;     // the setting
static bool applied = true;   // set_player1 matches `play`
static int alive = 0;         // Vergil objects now
static uint32_t made = 0;     // made so far
// read on the game thread, shown in the panel
static int p1_character = -2;
static bool p1_fields_ok = false;

void create(void* player, void* fields, void* user) {
    auto* f = static_cast<VergilFields*>(fields);
    f->tag = 'VRGL';
    f->serial = ++made;
    f->ss_index = ss::kFirstIndex;
    f->circle_enable = 1;
    ++alive;
    round_trip_hold(true);   // command 30's hold: SE's 60 while a Vergil lives
    char line[96];
    snprintf(line, sizeof line, "Vergil %u built at %p", f->serial, player);
    api->log(self, DMC4_LOG_INFO, line);
}

void destroy(void* player, void* fields, void* user) {
    --alive;
    if (alive <= 0) round_trip_hold(false);
    char line[96];
    snprintf(line, sizeof line, "Vergil %u destroyed (%p)", static_cast<VergilFields*>(fields)->serial, player);
    api->log(self, DMC4_LOG_INFO, line);
}

// His body's parts (uModel::mPartsDisp, player +0x13C; parts = the .mod's part numbers, SE's since Albam's conversion
// keeps them): SE uPlayerVergil::setupVergilModel 0x4F4780 sets every part on, then setBeowulfParts(Beowulf enabled):
// with the Yamato, parts 11-14 (the gauntlets) off and 0, 7, 15 on (setDevilWingParts' 4-6 only act in DT, on the DT
// model). Dante's setup clears 9 / 10 of the mask (0x7B498B, his own parts), so it's set after every unit ticked.
// Beowulf / Force Edge (V5) and DT (V6) will change it.
constexpr uint32_t kBodyPartsMask = 0xFFFF, kBodyPartsHuman = 0x87FF;
void body_parts() {
    for (int i = 0; i < api->players->count(); ++i) {
        void* p = api->players->get(i);
        if (!p || !api->players->class_fields(p)) continue;
        uint32_t& disp = at<uint32_t>(p, 0x13C);
        disp = (disp & ~kBodyPartsMask) | body_parts_for(p);   // Beowulf's gauntlets when held (weapons.cpp)
        const auto* f = static_cast<const VergilFields*>(api->players->class_fields(p));
        void* c = f ? f->dg_clone : nullptr;   // his Doppelganger: its own weapon and form
        if (c && api->version >= 17 && api->players->clone_alive(c) && api->players->class_fields(c)) {
            uint32_t& cd = at<uint32_t>(c, 0x13C);
            cd = (cd & ~kBodyPartsMask) | body_parts_for(c);
        }
    }
}

void on_frame(void*) {
    if (!applied) {
        applied = true;
        api->players->set_player1(play ? character : -1);
    }
    body_parts();
    void* p1 = api->players->get(0);
    p1_character = p1 ? api->players->character_of(p1) : -2;
    auto* f = static_cast<VergilFields*>(p1 ? api->players->class_fields(p1) : nullptr);
    p1_fields_ok = f && f->tag == 'VRGL';
}

void on_panel(void*) {
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(api->imgui_context()));
    const char* kJdc[] = {"SE (ec130_06)", "DanteJdc (ec002_00v0)"};
    if (ImGui::Combo("Judgement Cut effect", &g_jdc_effect, kJdc, 2)) api->config_set(self, "jdc_effect", g_jdc_effect ? "1" : "0");
    if (ImGui::Checkbox("Play as Vergil", &play)) {
        api->config_set(self, "play", play ? "1" : "0");
        applied = false;
    }
    ImGui::TextDisabled("Player 1 of the rooms built from now on (enter a room or restart to see it).");
    ImGui::Text("Character %d, %d alive, %u made", character, alive, made);
    if (p1_character == -2) ImGui::TextDisabled("No player 1");
    else ImGui::Text("Player 1: %s%s", api->players->character_name(p1_character) ? api->players->character_name(p1_character) : "?",
                     p1_fields_ok ? " (his memory is in place)" : "");
}

DMC4_PLUGIN_ABI_EXPORT()

DMC4_PLUGIN_EXPORT int dmc4_plugin_init(const dmc4_api* a, dmc4_plugin* s, dmc4_plugin_info* info) {
    api = a;
    self = s;
    info->name = "Vergil";
    info->version = "0.5 (his own class)";
    info->author = "dmc4_hook";
    info->description = "SE Vergil as a player class: Dante's class with his own files, motions and movement slots.";
    if (api->version < 15) {
        api->log(self, DMC4_LOG_ERROR, "needs plugin API 15 (player classes on their own object, motions, move helpers, coded attacks, motion flags, own weapons)");
        return 1;
    }

    dmc4_player_class cls = {};
    cls.size = sizeof cls;
    cls.name = "Vergil";
    cls.file = "pl030";
    cls.base = DMC4_CHAR_DANTE;
    cls.extra_size = sizeof(VergilFields);
    // none of Dante's attacks (his own come from MoveDef and this plugin), and his own object: a plain uPlayer with his
    // head / hair / coat / collision set up from his character file, Dante only as the role (player ID, bindings, save)
    cls.flags = DMC4_CLASS_OWN_MOVES | DMC4_CLASS_OWN_OBJECT;
    cls.slots = kSlots;
    cls.actions = kActions;
    cls.action_count = 13;
    cls.slot_count = kSlotCount;
    cls.create = create;
    cls.destroy = destroy;
    cls.motion = weapon_motion;   // API 16: idle / walk / runs / the stance by the held weapon (weapons.cpp)
    register_weapons();   // before any player is made: the character file's <weapons> name these classes
    character = api->players->register_class(self, &cls);
    if (character < 0) return 2;
    for (const auto& row : kTrickRows) api->players->add_move_row(self, character, row);
    api->players->add_move_row(self, character, kSwordRow);
    for (const auto& row : kFormRows) api->players->add_move_row(self, character, row);
    register_force_edge();
    register_round_trip();
    register_drive();
    register_beowulf();
    register_jce();
    register_hud();
    if (api->version >= 17) api->players->add_input_tick(self, doppel_input, nullptr);   // the Doppelganger (doppel.cpp)
    dmc4_shell_class form = {};
    form.size = sizeof form;
    form.name = "SSwordFormation";
    form.fields_size = sizeof(FormFields);
    form.update = form_update;
    form.hit = form_hit;
    form.wall = form_wall;
    g_form_cls = api->shells->register_class(self, &form);
    dmc4_shell_class mark = {};
    mark.size = sizeof mark;
    mark.name = "ComboBMark";
    mark.fields_size = sizeof(MarkFields);
    mark.update = mark_update;
    g_mark_cls = api->shells->register_class(self, &mark);
    dmc4_shell_class sword = {};
    sword.size = sizeof sword;
    sword.name = "SummonsSword";
    sword.fields_size = sizeof(SwordFields);
    sword.update = sword_update;
    sword.hit = sword_hit;
    sword.wall = sword_wall;
    g_sword_cls = api->shells->register_class(self, &sword);
    dmc4_shell_class cut = {};
    cut.size = sizeof cut;
    cut.name = "DSlash";
    cut.fields_size = sizeof(CutFields);
    cut.update = cut_shell_update;
    g_cut_cls = api->shells->register_class(self, &cut);
    if (g_sword_cls < 0) api->log(self, DMC4_LOG_ERROR, "the summoned sword's shell class didn't register");
    // the Judgement Cuts have no rows: cut_begin (slot 147) starts them
    static const uint32_t kCutIds[] = {ds::kIdCut, ds::kIdCutJr, ds::kIdAirCut, ds::kIdAirCutJr};
    for (uint32_t id : kCutIds) api->players->add_move(self, character, id, &cut_tick);
    // SE's isEnableColBit: which hit slots of his motions may turn on (slots.cpp)
    if (api->version >= 23 && !api->players->hit_slot_filter(self, character, &hit_slot_allowed))
        api->log(self, DMC4_LOG_WARN, "the hit slot filter isn't in: Force Edge hits land twice");

    const char* jdc = api->config_get(self, "jdc_effect");   // "plugin.vergil.jdc_effect"
    g_jdc_effect = jdc && jdc[0] == '1' ? 1 : 0;
    const char* saved = api->config_get(self, "play");   // "plugin.vergil.play" in dmc4_hook.cfg
    const char* env = std::getenv("DMC4_VERGIL_PLAYER1");
    play = (saved && saved[0] == '1') || (env && env[0] == '1');
    applied = !play;   // nothing to undo when off

    if (std::strcmp(api->imgui_version, IMGUI_VERSION) == 0) {
        void *alloc_fn, *free_fn, *user_data;
        api->imgui_allocators(&alloc_fn, &free_fn, &user_data);
        ImGui::SetAllocatorFunctions(reinterpret_cast<ImGuiMemAllocFunc>(alloc_fn), reinterpret_cast<ImGuiMemFreeFunc>(free_fn),
                                     user_data);
        api->on_panel(self, on_panel, nullptr);
    }
    api->on_frame(self, on_frame, nullptr);
    return 0;
}
