#include "skeet/weapon/fire_state.hpp"
#include "skeet/weapon/fire_diagnostics.hpp"
#include "skeet/engine/interface_call.hpp"
#include <cstring>

namespace skeet::weapon {
namespace {
template <class T> T field(const void* object, std::ptrdiff_t offset) {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof value);
    return value;
}
bool rule_blocks_fire(const FireStateBindings& bindings) { // complete 433DF22C
    return bindings.game_rules && *bindings.game_rules &&
           field<std::uint8_t>(*bindings.game_rules, bindings.offsets.rule_d720aea6) != 0;
}
}
static FireState evaluate_fire_state_impl(const FireStateBindings& bindings, void* player, void* weapon,
                              const client::Command& command, FireReadinessDiagnostic* trace) {
    FireState state;
    const auto reason = [trace](const char* value) { if (trace) trace->reason = value; };
    if (trace) {
        *trace = {};
        trace->time = *bindings.current_time;
        if (weapon) {
            trace->next_primary = field<float>(weapon, bindings.offsets.next_primary);
            trace->next_player = field<float>(player, bindings.offsets.player_next_attack);
            trace->ammunition = field<std::int32_t>(weapon, bindings.offsets.ammunition);
        }
    }
    if (!weapon) {
        reason("no_weapon");
        return state;
    }
    if (command.weapon_select &&
        command.weapon_select !=
            engine::invoke<std::int32_t>(static_cast<std::byte*>(weapon) + 8, 10)) {
        reason("weapon_selection");
        return state;
    }
    const auto& offsets = bindings.offsets;
    const auto definition = field<std::uint16_t>(weapon, offsets.weapon_definition);
    if ((definition == 4 || definition == 10) && field<std::uint8_t>(weapon, offsets.burst_mode) &&
        field<std::int32_t>(weapon, offsets.burst_remaining) > 0 &&
        *bindings.current_time >= field<float>(weapon, offsets.next_burst)) {
        state.primary_ready = state.burst_ready = true;
        reason("ready_burst");
        return state;
    }
    if (field<std::uint8_t>(player, offsets.player_block_bcb263a5)) {
        reason("player_block");
        return state;
    }
    if (rule_blocks_fire(bindings)) { reason("game_rules"); return state; }
    if (field<std::int32_t>(player, offsets.team) == 3 &&
        field<std::uint8_t>(player, offsets.player_state_a15c3105)) {
        reason("team_player_state");
        return state;
    }
    if (field<std::int32_t>(weapon, offsets.ammunition) == 0) {
        reason("empty_clip");
        return state;
    }
    const auto primary_time = *bindings.current_time;
    if (field<float>(player, offsets.player_next_attack) > primary_time) {
        reason("player_cooldown");
        return state;
    }
    reason("weapon_cooldown");
    // COMISS/JBE admits unordered primary timestamps. Negating the ordered
    // greater-than comparison preserves that branch for a NaN input.
    if (!(field<float>(weapon, offsets.next_primary) > primary_time)) {
        bool permitted = true;
        if (field<std::int32_t>(player, offsets.shots_fired) > 0)
            permitted = engine::invoke<bool>(weapon, 430);
        reason(permitted ? "revolver_gate" : "weapon_virtual_gate");
        if (permitted) {
            if (field<std::uint16_t>(weapon, offsets.weapon_definition) != 64)
                state.primary_ready = true;
            else if (field<std::int32_t>(weapon, offsets.weapon_state_9e2078a1) == 208 &&
                     !(field<float>(weapon, offsets.postpone_fire) >= primary_time))
                state.primary_ready = true;
        }
    }
    if (state.primary_ready) reason("ready");
    // The native owner reads prediction time again after the virtual query.
    if (field<float>(weapon, offsets.next_secondary) > *bindings.current_time)
        return state;
    if (field<std::uint16_t>(weapon, offsets.weapon_definition) == 64) {
        if (field<std::int32_t>(player, offsets.shots_fired) > 0 ||
            field<std::int32_t>(weapon, offsets.weapon_state_9e2078a1) == 208 ||
            (command.movement.buttons & 1))
            return state;
    }
    state.secondary_ready = true;
    return state;
}
FireState evaluate_fire_state(const FireStateBindings& b, void* p, void* w,
                              const client::Command& c) {
    return evaluate_fire_state_impl(b,p,w,c,nullptr);
}
FireState evaluate_fire_state_diagnostic(const FireStateBindings& b, void* p, void* w,
                              const client::Command& c, FireReadinessDiagnostic& trace) {
    return evaluate_fire_state_impl(b,p,w,c,&trace);
}
} // namespace skeet::weapon
