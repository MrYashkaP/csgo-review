#pragma once
#include <algorithm>
#include <cstdint>
namespace skeet::network {
inline constexpr std::int32_t instant_firing_span(std::int32_t count, bool instant) noexcept {
    return instant ? std::min(count, 16) : count;
}
// Use the established configured budget. Increasing a local request does not
// establish server support and can produce client/server movement corrections.
inline constexpr std::int32_t instant_requested_budget(std::int32_t configured,
                                                       bool /*active*/) noexcept {
    return configured;
}
inline constexpr std::int32_t exploit_charge_limit(std::int32_t budget,
    std::int32_t fake_lag, bool instant) noexcept {
    const auto reserve = instant ? 1 : fake_lag;
    const auto available = std::int64_t(budget) - reserve - 1;
    return std::int32_t(std::clamp<std::int64_t>(available, 1, 15));
}
}
