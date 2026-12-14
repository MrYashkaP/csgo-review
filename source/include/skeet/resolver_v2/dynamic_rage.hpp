#pragma once
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <atomic>

namespace skeet::resolver_v2 {
// Lab-only UI state, deliberately separate from recovered engine/config layouts.
// These toggles are session scoped; existing manual values are never overwritten.
inline std::uint8_t dynamic_rage_enabled=1;
inline std::uint8_t manual_hit_chance=0;
inline std::uint8_t manual_damage=0;
inline std::uint8_t manual_point_scale=0;
inline std::atomic<unsigned> runtime_options{1u};
inline void publish_runtime_options() noexcept {
    const unsigned value=(dynamic_rage_enabled ? 1u : 0u) |
        (manual_hit_chance ? 2u : 0u) | (manual_damage ? 4u : 0u) |
        (manual_point_scale ? 8u : 0u);
    runtime_options.store(value,std::memory_order_relaxed);
}
inline bool automatic_chance() noexcept {return (runtime_options.load(std::memory_order_relaxed)&3u)==1u;}
inline bool dynamic_enabled() noexcept {return (runtime_options.load(std::memory_order_relaxed)&1u)!=0;}

inline float dynamic_point_scale(float manual) noexcept {
    return (runtime_options.load(std::memory_order_relaxed)&9u)==1u ? 1.f : manual;
}
inline int acquisition_hit_chance(int manual) noexcept {
    return automatic_chance() ? 55 : manual;
}
struct ShotConditions {
    float spread=0;
    float inaccuracy=0;
    bool target_airborne=false;
    unsigned compatible_poses=1;
    unsigned candidate_count=1;
    int target_health=0;
    float predicted_damage=0;
};
// Risk policy, not an estimate of true hit probability. The actual engine
// sampling test still has to meet this requirement before a shot is accepted.
inline float dynamic_hit_chance(const ShotConditions& conditions,float manual) noexcept {
    if (!automatic_chance()) return manual;
    if (!std::isfinite(conditions.spread) || !std::isfinite(conditions.inaccuracy) ||
        conditions.spread<0 || conditions.inaccuracy<0 || !conditions.candidate_count ||
        conditions.compatible_poses>conditions.candidate_count || conditions.candidate_count>7 ||
        !std::isfinite(conditions.predicted_damage) || conditions.predicted_damage<0) return 1.f;
    if (!std::isfinite(conditions.spread+conditions.inaccuracy)) return 1.f;
    // The sampled hit chance already falls as spread grows, so dispersion does
    // not raise the requirement again. Pose ambiguity is handled by point
    // selection (consensus scanning), which a higher requirement cannot fix.
    // A weak chip-damage path needs more repeatability than a lethal hit.
    // Unknown damage/health contributes no invented lethality estimate.
    const float multi_shot_risk=conditions.target_health>0 && conditions.predicted_damage>0 ?
        1.f-std::clamp(conditions.predicted_damage/float(conditions.target_health),0.f,1.f) : 0.f;
    return std::clamp(.55f+.10f*multi_shot_risk,.55f,.95f);
}
inline std::int32_t dynamic_minimum_damage(std::int32_t manual,bool hotkey_override) noexcept {
    // Zero is the native per-target Auto calculation (health, weapon damage and
    // shots-to-kill), not zero damage. Override hotkeys retain exact semantics.
    return (runtime_options.load(std::memory_order_relaxed)&5u)==1u && !hotkey_override ? 0 : manual;
}
} // namespace skeet::resolver_v2
