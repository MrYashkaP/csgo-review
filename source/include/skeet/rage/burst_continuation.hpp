#pragma once
#include "skeet/client/command_frame.hpp"
#include <functional>
#include <cstdint>
#include <memory>
#include <chrono>
#include "skeet/weapon/fire_diagnostics.hpp"
#include "skeet/network/burst_feasibility.hpp"

namespace skeet::rage {
// Source-owned, command-thread-local handoff. No recovered engine layout changes.
// Owns immutable record data through its callbacks, never a candidate-vector pointer.
struct BurstContinuation {
    std::int32_t parent = 0;
    std::uint32_t weapon = 0;
    bool armed = false, consumed = false;
    std::uint64_t generation = 0;
    bool evaluating = false, publishing = false;
    std::int32_t first_tick = -1, ready_tick = -1, selected_tick = -1;
    std::int32_t selected_command = -1;
    unsigned tested = 0, cooldown_ticks = 0, rejected = 0;
    unsigned evaluation_calls = 0, evaluation_deferred = 0;
    double evaluation_us = 0;
    double phase_us = 0;
    std::array<double,6> stage_us{}; // capture, Lua, movement, angles, publish, predict/finalize
    network::BurstFeasibility feasibility{};
    int generated_budget = 0;
    int local_budget = 0, charge_limit = 0, available_charge = 0, choked = 0;
    int history_cap = -1;
    float interval = 0;
    const char* reason = "not_evaluated";
    bool readiness_seen = false, same_clock = false;
    weapon::FireReadinessDiagnostic first_readiness{}, last_readiness{};
    void observe_readiness(const weapon::FireReadinessDiagnostic& value) noexcept {
        if (consumed) return;
        if (!readiness_seen) { first_readiness = value; readiness_seen = true; }
        last_readiness = value;
    }
    std::shared_ptr<void> lifetime;
    std::function<bool(client::CommandFrame&, client::Command&)> evaluate;
    std::function<void(client::CommandFrame&)> publish;
    std::function<void(const BurstContinuation&, const char*)> report;
    void finish(const char* outcome) {
        if (armed && report) {
            const auto snapshot = *this;
            snapshot.report(snapshot, outcome);
        }
    }
    void reset() {
        const auto next = generation + 1;
        *this = {};
        generation = next;
    }
    void publish_frame(client::CommandFrame& frame) {
        if (!armed || publishing || !publish) return;
        const auto serial = generation;
        const auto keep_alive = lifetime;
        const auto callback = publish;
        publishing = true;
        try { callback(frame); }
        catch (...) { if (generation == serial) publishing = false; throw; }
        if (generation == serial) publishing = false;
    }
    bool matches(std::int32_t command, std::uint32_t current_weapon) const noexcept {
        return armed && command == parent && current_weapon == weapon;
    }
    bool prepare(std::int32_t command, client::CommandFrame& frame,
                 client::Command& generated, bool ready) {
        if (!matches(command, frame.weapon_address)) return false;
        generated.movement.buttons &= ~1u;
        if (evaluating) return true;
        if (consumed) return true;
        ++tested;
        if (!ready) { ++cooldown_ticks; return true; }
        if (ready_tick == -1) ready_tick = frame.tick_base_c8;
        if (!evaluate) { reason = "missing_evaluator"; ++rejected; return true; }
        // A failed trace-heavy evaluation must not repeat on every cloned tick.
        // A single invocation may exceed this budget; it gates retries only.
        if (evaluation_calls >= 2 || evaluation_us >= 2000.0) {
            ++evaluation_deferred;
            return true;
        }
        const auto serial = generation;
        const auto keep_alive = lifetime;
        const auto callback = evaluate;
        evaluating = true;
        ++evaluation_calls;
        const auto started = std::chrono::steady_clock::now();
        bool accepted = false;
        try { accepted = callback(frame, generated); }
        catch (...) { if (generation == serial) evaluating = false; throw; }
        if (generation != serial) { generated.movement.buttons &= ~1u; return true; }
        evaluation_us += std::chrono::duration<double, std::micro>(
            std::chrono::steady_clock::now()-started).count();
        evaluating = false;
        if (accepted) {
            generated.movement.buttons |= 1u;
            consumed = true;
            selected_tick = frame.tick_base_c8;
            selected_command = generated.number;
            reason = "accepted";
        } else ++rejected;
        return true;
    }
};
inline thread_local BurstContinuation burst_continuation;
}
