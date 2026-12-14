// plugin.cpp: Special Edition Vergil as a player class (Vibed/Vergil/README.md): registration, panel. Who plays him is
// dmc4_hook's to decide (sdk/CharacterSelect: the game's character prompt, the Plugins panel, netplay).
#include "vergil.hpp"
#include "imgui.h"

const dmc4_api* api;
dmc4_plugin* self;
int character = -1;

static int alive = 0;         // Vergil objects now
static uint32_t made = 0;     // made so far
// read on the game thread, shown in the panel
static int p1_character = -2;
static bool p1_fields_ok = false;

void create(void* player, void* fields_memory, void*) {
    auto* fields = static_cast<VergilFields*>(fields_memory);
    fields->tag = 'VRGL';
    fields->serial = ++made;
    fields->ss_index = ss::kFirstIndex;
    fields->circle_enable = 1;
    // the "none" values (the memory comes zeroed: 0 is a motion / a state)
    fields->seq_speed_motion = 0xFFFF;
    fields->fx_motion = 0xFFFF;
    fields->move_motion = 0xFFFF;
    fields->rapid_melee = cb::kNotInRapid;
    fields->dmc5_prev_frame = -1.0f;
    ++alive;
    char line[96];
    snprintf(line, sizeof line, "Vergil %u built at %p", fields->serial, player);
    api->log(self, DMC4_LOG_INFO, line);
}

void destroy(void* player, void* fields_memory, void*) {
    --alive;
    hud_forget(player);   // its HUD state is keyed by the player object, which the next room may reuse
    doppel_destroy(static_cast<VergilFields*>(fields_memory));   // his clone goes with him (the hook keeps a clone alone)
    char line[96];
    snprintf(line, sizeof line, "Vergil %u destroyed (%p)", static_cast<VergilFields*>(fields_memory)->serial, player);
    api->log(self, DMC4_LOG_INFO, line);
}

// His body's parts (uModel::mPartsDisp; parts = the .mod's part numbers, SE's since Albam's conversion keeps them),
// by the held weapon and his form (weapons.cpp body_parts_for, devil.cpp). Dante's setup clears 9 / 10 of the mask
// (0x7B498B, his own parts), so it's set after every unit ticked.
constexpr uint32_t kBodyPartsMask = 0xFFFF;
static void set_body_parts(void* player) {
    uint32_t& display = at<uint32_t>(player, pf::kPartsDisp);
    display = (display & ~kBodyPartsMask) | body_parts_for(player);
}
void body_parts() {
    for (int index = 0; index < api->players->count(); ++index) {
        void* player = api->players->get(index);
        const VergilFields* fields = fields_of(player);
        if (!fields) continue;
        set_body_parts(player);
        void* clone = fields->dg_clone;   // his Doppelganger: its own weapon and form
        if (clone && api->players->clone_alive(clone) && fields_of(clone)) set_body_parts(clone);
    }
}

void on_frame(void*) {
    body_parts();
    void* player1 = api->players->get(0);
    p1_character = player1 ? api->players->character_of(player1) : -2;
    const VergilFields* fields = fields_of(player1);
    p1_fields_ok = fields && fields->tag == 'VRGL';
}

void on_panel(void*) {
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(api->imgui_context()));
    const char* kJdc[] = {"SE (ec130_06)", "DanteJdc (ec002_00v0)"};
    if (ImGui::Combo("Judgement Cut effect", &g_jdc_effect, kJdc, 2)) api->config_set(self, "jdc_effect", g_jdc_effect ? "1" : "0");
    const char* pick = api->players->player1_pick();
    ImGui::Text("Player 1's pick: %s", pick && *pick ? pick : "the game's choice");
    ImGui::TextDisabled("Picked on the game's character prompt or dmc4_hook's Plugins panel (Player 1).");
    ImGui::Text("Character %d, %d alive, %u made", character, alive, made);
    if (p1_character == -2) ImGui::TextDisabled("No player 1");
    else ImGui::Text("Player 1: %s%s", api->players->character_name(p1_character) ? api->players->character_name(p1_character) : "?",
                     p1_fields_ok ? " (his memory is in place)" : "");
}

DMC4_PLUGIN_ABI_EXPORT()

DMC4_PLUGIN_EXPORT int dmc4_plugin_init(const dmc4_api* host_api, dmc4_plugin* plugin, dmc4_plugin_info* info) {
    api = host_api;
    self = plugin;
    info->name = "Vergil";
    info->version = "0.7";
    info->author = "dmc4_hook";
    info->description = "SE Vergil as a player class: Dante's class with his own files, motions and movement slots.";
    if (api->version < 28) {   // the plugin ships with its hook: every function it calls is there from 28 on
        api->log(self, DMC4_LOG_ERROR, "needs plugin API 28 (dmc4_hook built with this plugin)");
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
    cls.checksum = fields_checksum;   // API 27: netplay's compare of his fields (dodge.cpp)
    register_weapons();   // before any player is made: the character file's <weapons> name these classes
    character = api->players->register_class(self, &cls);
    if (character < 0) return 2;
    // SE's isSnatchPlayer: he locks onto Grim Grips and wakes those on pads, and his air trick to one is the Grim Trick
    // (tricks.cpp; dmc4_hook sdk/GripLockOn, API 30)
    if (api->version >= 30) api->players->allow_grips(self, character, trick::kActGrimTrick);
    for (const auto& row : kTrickRows) api->players->add_move_row(self, character, row);
    api->players->add_move_row(self, character, kSwordRow);
    for (const auto& row : kFormRows) api->players->add_move_row(self, character, row);
    register_force_edge();
    register_round_trip();
    register_drive();
    register_beowulf();
    register_jce();
    register_dmc5();
    register_dodge();
    register_hud();
    register_wall_run();
    api->players->add_input_tick(self, doppel_input, nullptr);   // the Doppelganger (doppel.cpp)
    api->players->camera_focus(self, doppel_camera_focus, nullptr);   // API 28: his camera keeps it in view (doppel.cpp)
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
    if (!api->players->hit_slot_filter(self, character, &hit_slot_allowed))
        api->log(self, DMC4_LOG_WARN, "the hit slot filter isn't in: Force Edge hits land twice");

    const char* jdc = api->config_get(self, "jdc_effect");   // "plugin.vergil.jdc_effect"
    g_jdc_effect = jdc && jdc[0] == '1' ? 1 : 0;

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
