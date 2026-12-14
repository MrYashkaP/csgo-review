#include "skeet/misc/clan_tag.hpp"
#include "skeet/engine/interface_call.hpp"
#include <bit>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <string_view>

namespace skeet::misc {
namespace {
template <class T> T read(void* object, std::uint32_t offset) {
    T value;
    std::memcpy(&value, static_cast<std::byte*>(object) + offset, sizeof(value));
    return value;
}
std::int32_t signed_bits(std::uint32_t value) {
    return std::bit_cast<std::int32_t>(value);
}
}
std::int32_t ClanTagClock::mean_latency_ticks() const {
    return lagcomp::mean_history_timing_ticks(latency);
}
std::int32_t ClanTagClock::corrected_client_tick() const {
    auto result = client_tick;
    if (acknowledged_tick && outgoing_tick) {
        const auto difference = std::uint32_t(*outgoing_tick) - std::uint32_t(*acknowledged_tick);
        if (difference - 1 < 9)
            result = signed_bits(std::uint32_t(result) + difference);
    }
    return result;
}
void ClanTagRuntime::reset() noexcept {
    was_enabled = 0;
    last_frame = -1;
}
void ClanTagRuntime::update() {
    if (!set_tag)
        return;
    if (!*enabled) {
        if (!was_enabled)
            return;
        was_enabled = 0;
        if (!engine::invoke<bool>(engine, 26) || !clan_id_cvar ||
            !read<std::uint32_t>(clan_id_cvar, 0x60))
            return;
        const auto callbacks = read<void**>(clan_id_cvar, 0x54);
        using Callback = void (*)(void*, const char*, float);
        reinterpret_cast<Callback>(callbacks[0])(static_cast<std::byte*>(clan_id_cvar) + 0x18, "",
                                                 0.0f);
        return;
    }
    if (!clock || !std::isfinite(clock->interval_per_tick) || clock->interval_per_tick <= 0.f)
        return;
    // Type-in, short glitch, bracket pulse, and a clean held word.
    // ASCII-only frames remain inside the engine's 15-byte tag budget.
    static constexpr std::array<std::string_view, 32> frames{
        "a_", "as_", "asu_", "asur_", "asura_", "asura", "asura", "asura",
        "[asura]", "[asura]", "<asura>", "<asura>", "asura", "asura", "asura", "asura",
        "a5ura", "asura", "asur4", "asura", "[asura]", "asura", "asura", "asura",
        "asura_", "asur_", "asu_", "as_", "a_", "_", "_", "_"};
    static_assert([]{for(auto value:frames)if(value.size()>15)return false;return true;}());
    const auto tick = std::uint32_t(clock->mean_latency_ticks()) +
                      std::uint32_t(clock->corrected_client_tick());
    auto* rules = game_rules ? *game_rules : nullptr;
    const auto phase = rules ? read<std::int32_t>(rules, game_phase_offset) : 0;
    const auto ticks_per_frame = std::max(1.0, std::round(0.18 / double(clock->interval_per_tick)));
    const auto frame = phase == 4 || phase == 5 ? 5 :
        std::int32_t(std::fmod(std::floor(double(tick) / ticks_per_frame), double(frames.size())));
    if (was_enabled && last_frame >= 0 && std::size_t(last_frame) < frames.size() &&
        frames[std::size_t(frame)] == frames[std::size_t(last_frame)])
        return;
    last_frame = frame;
    const auto* tag = frames[std::size_t(frame)].data();
    changed = 1;
    set_tag(tag, tag);
    was_enabled = 1;
    changed = 0;
}
} // namespace skeet::misc
