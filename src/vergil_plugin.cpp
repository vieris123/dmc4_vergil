// vergil_plugin.cpp: Special Edition Vergil as a player class (Vibed/Vergil/README.md). Plugin API 11.
//
// The class "Vergil" (file prefix pl030) is copied from Dante's (Decision 1: Dante is the placeholder), with memory of
// his own (VergilFields). His files (models, coat chains, motion banks, walk / run remaps) come from his character file
// nativePC\character\vergil.xml. V3 M1 (Vibed/Vergil/v3_moves.md): his movement slots, as SE's uPlayerVergil has them
// with the Yamato in hand (Beowulf / Force Edge are V5): battle footwork, lock-on stance, taunts, flips, and the shared
// uPlayer code in place of Dante's styles and air hike. "Play as Vergil" makes him player 1 of every room built from
// then on; it's off by default (the plugin's setting "play", or the environment variable DMC4_VERGIL_PLAYER1=1 for test
// runs). The panel shows whether player 1 is his class.
// Build: build.bat at the repo root (32-bit MSVC, needs a dmc4_hook checkout). Install: copy build\vergil.dll into the
// game folder's plugins\.
#include "dmc4_plugin.h"
#include "imgui.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static const dmc4_api* api;
static dmc4_plugin* self;
static int character = -1;   // his character number

// His own members, after Dante's object. Placeholder content for now: a tag to prove the memory is his, and a counter
// his create / destroy keep.
struct VergilFields {
    uint32_t tag;        // 'VRGL' once created
    uint32_t serial;     // which Vergil this is (1, 2, ...)
    float concentration; // V6
    uint32_t taunts;     // taunts so far: picks between a rank's two (SE rolls MtRandom; this rolls back with him)
    uint8_t reserved[240];
};
static_assert(sizeof(VergilFields) == 256, "keep the size a multiple of 16");

// ---- his slots (DX9 Dante's vtable numbering; SE uPlayerVergil's numbers in Vibed/RE/vergil_se.md) ----
// The DX9 uPlayer fields they use (dmc4_hook sdk/uPlayer.hpp): the action phase mBdyAction[1].phase +0x1504, the
// action number +0x14F0, mMotionFrameEnd[0] +0x2A54, the velocity +0xEC0 / +0xED0, the lock-on stance mPose: motTbl
// +0x16DC, minRad / maxRad +0x16E8 / +0x16EC.
template <typename T> static T& at(void* p, uintptr_t off) { return *reinterpret_cast<T*>(static_cast<char*>(p) + off); }

static void clear_speed(void* pl) {   // uPlayer::clearSpd
    static const uintptr_t kSpeed[] = {0xEC0, 0xEC4, 0xEC8, 0xED0, 0xED4, 0xED8};
    for (int i = 0; i < 6; ++i) at<float>(pl, kSpeed[i]) = 0.0f;
}

// SE uPlayerVergil::poseMotionTblRockon (0x12439F8): the lock-on stance motions, 6 directions x 7 (his bank 2)
static const int kPoseRockon[6][7] = {
    {0x209, 0x209, 0x209, 0x209, 0x209, 0x209, 0x209}, {0x217, 0x217, 0x217, 0x217, 0x217, 0x217, 0x217},
    {0x228, 0x228, 0x228, 0x228, 0x228, 0x228, 0x228}, {0x210, 0x210, 0x210, 0x210, 0x210, 0x210, 0x210},
    {0x221, 0x221, 0x221, 0x221, 0x221, 0x221, 0x221}, {0x202, 0x202, 0x202, 0x202, 0x202, 0x202, 0x202},
};

// 106 getBattleFootworkMotionNo (SE 173): 0x200 with the Yamato (Beowulf 0x300, Force Edge 0x400: V5)
static int __fastcall battle_footwork(void*, void*) { return 0x200; }

// 140 setupLongWeaponChange (SE 214): the base's, then his stance table and its +-70 degree limit
static void __fastcall long_weapon_change(void* pl, void*) {
    using Fn = void(__fastcall*)(void*, void*);
    reinterpret_cast<Fn>(api->players->base_slot(character, 140))(pl, nullptr);
    at<const void*>(pl, 0x16DC) = kPoseRockon;
    at<float>(pl, 0x16E8) = -1.2217305f;
    at<float>(pl, 0x16EC) = 1.2217305f;
}

// 142 checkWJumpBegin (SE 216 is uPlayer's): no air hike (Dante's 142 adds it)
static bool __fastcall wall_jump_begin(void* pl, void*) {
    using Fn = bool(__fastcall*)(void*, void*);
    return reinterpret_cast<Fn>(api->players->player_slot(142))(pl, nullptr);
}

// 147 checkBeforeAction (SE 224): uPlayer's (dash, holy action, weapon change), without Dante's style actions
static bool __fastcall before_action(void* pl, void*) {
    using Fn = bool(__fastcall*)(void*, void*);
    return reinterpret_cast<Fn>(api->players->player_slot(147))(pl, nullptr);
}

// 160 setProvokeMtn (SE 240): his taunts by style rank (bank 0 blocks 150-153, 158, 166)
static void __fastcall taunt(void* pl, void*) {
    auto* f = static_cast<VergilFields*>(api->players->class_fields(pl));
    const uint32_t pick = f ? f->taunts++ & 1 : 0;
    const float r = api->game->style_rank();
    const int rank = r >= 0.0f && r < 8.0f ? static_cast<int>(r) : -1;   // E D C B A S SS SSS = 0-7
    int motion = 150;
    if (rank >= 0 && rank <= 2) motion = 150 + pick;
    else if (rank == 3 || rank == 4) motion = 152 + pick;
    else if (rank == 5 || rank == 6) motion = pick ? 166 : 158;
    else if (rank == 7) motion = 158;
    api->players->set_motion(pl, motion, 0, 10.0f, 0.0f, 1.0f);
}

// 164 moveActFlipped (SE 247) / 166 moveActFlip (SE 249): his Yamato forms 0x101 / 0x102, then back to footwork
static void flip_step(void* pl, int motion, float footwork_interp) {
    int& phase = at<int>(pl, 0x1504);
    if (phase == 0) {
        clear_speed(pl);
        api->players->set_motion(pl, motion, 4, 3.0f, 0.0f, 1.0f);
        ++phase;
    } else if (phase == 1 && at<uint8_t>(pl, 0x2A54) == 1) {
        api->players->set_action_footwork(pl, footwork_interp, 1);
    }
}
static void __fastcall flipped(void* pl, void*) { flip_step(pl, 0x101, 9.0f); }
static void __fastcall flip(void* pl, void*) { flip_step(pl, 0x102, 10.0f); }

static const dmc4_player_slot kSlots[] = {
    {106, reinterpret_cast<void*>(&battle_footwork)}, {140, reinterpret_cast<void*>(&long_weapon_change)},
    {142, reinterpret_cast<void*>(&wall_jump_begin)}, {147, reinterpret_cast<void*>(&before_action)},
    {160, reinterpret_cast<void*>(&taunt)},           {164, reinterpret_cast<void*>(&flipped)},
    {166, reinterpret_cast<void*>(&flip)},
};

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
    info->version = "0.2 (V3 M1: his movement)";
    info->author = "dmc4_hook";
    info->description = "SE Vergil as a player class: Dante's class with his own files, motions and movement slots.";
    if (api->version < 11) {
        api->log(self, DMC4_LOG_ERROR, "needs plugin API 11 (player classes, motions)");
        return 1;
    }

    dmc4_player_class cls = {};
    cls.size = sizeof cls;
    cls.name = "Vergil";
    cls.file = "pl030";
    cls.base = DMC4_CHAR_DANTE;
    cls.extra_size = sizeof(VergilFields);
    cls.flags = DMC4_CLASS_OWN_MOVES;   // none of Dante's attacks: his own come with V3 M2-M4
    cls.slots = kSlots;
    cls.slot_count = sizeof kSlots / sizeof kSlots[0];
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
