// vergil_plugin.cpp: Special Edition Vergil as a player class (Vibed/Vergil/README.md). Plugin API 10.
//
// V2, first step: the class "Vergil" (file prefix pl030) copied from Dante's, with no slot replaced yet, so he plays
// exactly as Dante (Decision 1: Dante is the placeholder), plus memory of his own (VergilFields). "Play as Vergil" makes
// him player 1 of every room built from then on; it's off by default (the plugin's setting "play", or the environment
// variable DMC4_VERGIL_PLAYER1=1 for test runs). The panel shows whether player 1 is his class.
// Build: build.bat at the repo root (32-bit MSVC, needs a dmc4_hook checkout). Install: copy build\vergil.dll into the
// game folder's plugins\.
#include "dmc4_plugin.h"
#include "imgui.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static const dmc4_api* api;
static dmc4_plugin* self;

// His own members, after Dante's object. Placeholder content for now: a tag to prove the memory is his, and a counter
// his create / destroy keep.
struct VergilFields {
    uint32_t tag;        // 'VRGL' once created
    uint32_t serial;     // which Vergil this is (1, 2, ...)
    float concentration; // V6
    uint8_t reserved[244];
};
static_assert(sizeof(VergilFields) == 256, "keep the size a multiple of 16");

static int character = -1;   // his character number
static bool play = false;     // the setting
static bool applied = true;   // set_player1 matches `play`
static int alive = 0;         // Vergil objects now
static uint32_t made = 0;     // made so far
// read on the game thread, shown in the panel
static int p1_character = -2;
static bool p1_fields_ok = false;

static void create(void* player, void* fields, void* user) {
    auto* f = static_cast<VergilFields*>(fields);
    f->tag = 'VRGL';
    f->serial = ++made;
    ++alive;
    char line[96];
    snprintf(line, sizeof line, "Vergil %u built at %p", f->serial, player);
    api->log(self, DMC4_LOG_INFO, line);
}

static void destroy(void* player, void* fields, void* user) {
    --alive;
    char line[96];
    snprintf(line, sizeof line, "Vergil %u destroyed (%p)", static_cast<VergilFields*>(fields)->serial, player);
    api->log(self, DMC4_LOG_INFO, line);
}

static void on_frame(void*) {
    if (!applied) {
        applied = true;
        api->players->set_player1(play ? character : -1);
    }
    void* p1 = api->players->get(0);
    p1_character = p1 ? api->players->character_of(p1) : -2;
    auto* f = static_cast<VergilFields*>(p1 ? api->players->class_fields(p1) : nullptr);
    p1_fields_ok = f && f->tag == 'VRGL';
}

static void on_panel(void*) {
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(api->imgui_context()));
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
    info->version = "0.1 (V2: Dante placeholder)";
    info->author = "dmc4_hook";
    info->description = "SE Vergil as a player class. For now a copy of Dante's class with his own memory.";
    if (api->version < 10) {
        api->log(self, DMC4_LOG_ERROR, "needs plugin API 10 (player classes)");
        return 1;
    }

    dmc4_player_class cls = {};
    cls.size = sizeof cls;
    cls.name = "Vergil";
    cls.file = "pl030";
    cls.base = DMC4_CHAR_DANTE;
    cls.extra_size = sizeof(VergilFields);
    cls.create = create;
    cls.destroy = destroy;
    character = api->players->register_class(self, &cls);
    if (character < 0) return 2;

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
