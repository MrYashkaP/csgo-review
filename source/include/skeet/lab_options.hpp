#pragma once
#include <atomic>
#include <cstdint>

namespace skeet::lab {
// Session-scoped lab switches, shown in RAGE > Aimbot as "(lab)" rows. They are
// not written to configs. Workers read the published atomic, never these bytes.
inline std::uint8_t shot_log_enabled = 1;
inline std::uint8_t tick_log_enabled = 0;
inline std::uint8_t keep_resolver_memory = 1;
inline std::uint8_t consensus_when_uncertain = 1;
inline std::uint8_t random_body_jitter = 0;
inline std::uint8_t skip_generated_scripts = 0;

enum Option : unsigned {
    shot_log = 1u,
    tick_log = 2u,
    resolver_memory = 4u,
    uncertain_consensus = 8u,
    body_jitter = 16u,
    skip_scripts = 32u,
};
inline std::atomic<unsigned> options{shot_log | resolver_memory | uncertain_consensus};

inline void publish_options() noexcept {
    unsigned value = 0;
    if (shot_log_enabled) value |= shot_log;
    if (tick_log_enabled) value |= tick_log;
    if (keep_resolver_memory) value |= resolver_memory;
    if (consensus_when_uncertain) value |= uncertain_consensus;
    if (random_body_jitter) value |= body_jitter;
    if (skip_generated_scripts) value |= skip_scripts;
    options.store(value, std::memory_order_relaxed);
}
inline bool enabled(Option option) noexcept {
    return (options.load(std::memory_order_relaxed) & unsigned(option)) != 0;
}
} // namespace skeet::lab
