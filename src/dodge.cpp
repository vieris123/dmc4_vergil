// dodge.cpp: the perfect dodge (ours, the user 2026-12-13; SE's justEscape only fed Concentration, dropped). An enemy
// attack reaching the dodge sensor his evasive move left (dmc4_hook sdk/PerfectDodge: jumps, rolls and side steps make
// it in the game's code, Trick Side / Down here in tricks.cpp) gives him a segment of Devil Trigger gauge on top of the
// game's own dodge payout, counts towards the Concentration stand-in (dodge_count, read by nothing yet) and starts
// dmc4_hook's slow time (sdk/SlowTime: its two phases are hook settings, so every character shares them). The
// Doppelganger's dodges don't count.
#include "vergil.hpp"
#include <cstring>

namespace {

constexpr float kDodgeGauge = 1000.0f;   // one segment of the DT gauge (the user's pick)

void on_perfect_dodge(void* player, void* attacker, void* user) {
    (void)attacker;
    (void)user;
    VergilFields* fields = fields_of(player);
    if (!fields || api->players->clone_owner(player)) return;
    float max_gauge = 0.0f;
    api->players->dt_gauge(player, &max_gauge);
    float& dt_gauge = at<float>(player, pf::kDtGauge);
    dt_gauge = dt_gauge + kDodgeGauge < max_gauge ? dt_gauge + kDodgeGauge : max_gauge;
    if (fields->dodge_count < 0xFFFF) ++fields->dodge_count;
    api->players->slow_time(player);
}

} // namespace

void register_dodge() {
    if (!api->players->on_perfect_dodge(self, on_perfect_dodge, nullptr))
        api->log(self, DMC4_LOG_ERROR, "no perfect dodge events (dmc4_hook sdk/PerfectDodge)");
}

// netplay's per-player compare (dmc4_hook player_classes::fields_checksum, the battle snapshot): his fields with what
// differs between machines left out (unit / clone pointers, the thrown sword's handle, the log serial, the
// Doppelganger ring's tick stamps, which count from boot), FNV-1a over the rest
uint32_t fields_checksum(void* player, const void* fields_memory, void* user) {
    (void)player;
    (void)user;
    VergilFields copy;
    std::memcpy(&copy, fields_memory, sizeof copy);
    copy.trick_target = copy.ds_target = copy.lag_target = copy.dg_clone = copy.reflect_target = nullptr;
    for (void*& hit : copy.last_hit) hit = nullptr;
    copy.rt_shell = 0;
    copy.serial = 0;
    for (VergilFields::DgInput& entry : copy.dg_hist) entry.tick = 0;
    uint32_t hash = 2166136261u;
    const auto* bytes = reinterpret_cast<const uint8_t*>(&copy);
    for (size_t index = 0; index < sizeof copy; ++index) hash = (hash ^ bytes[index]) * 16777619u;
    return hash ? hash : 1u;
}
