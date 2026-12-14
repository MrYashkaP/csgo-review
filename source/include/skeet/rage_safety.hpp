#pragma once
#include "rage_hitchance.hpp"
#include "rage_segments.hpp"
#include "skeet/resolver_runtime/candidate_limits.hpp"

namespace skeet {
struct RageResolverHitboxes {
    using View=std::span<const RageScanHitbox>;
    std::array<View,resolver_runtime::maximum_candidates> values{};
    std::size_t count=3;
    RageResolverHitboxes(View a={},View b={},View c={}) : values{a,b,c} {}
    View& operator[](std::size_t i) noexcept { return values[i]; }
    const View& operator[](std::size_t i) const noexcept { return values[i]; }
    auto begin() const noexcept { return values.begin(); }
    auto end() const noexcept { return values.begin()+size(); }
    std::size_t size() const noexcept { return count <= values.size() ? count : values.size(); }
};
// Scanner's three-hypothesis safe-point gate, 0x4335F44A..0x4335F6FB.
// Head checks use the engine hitbox clipper and reject closer body intersections.
// Other hitgroups require a qualifying capsule intersection in every hypothesis.
// The head path requires a populated first hitbox in all three input sets.
bool rage_point_safe(const RageRay&, std::int32_t requested_hitgroup,
                     float minimum_hitgroup_multiplier, const RageResolverHitboxes&,
                     const RageBoxClipper&);
} // namespace skeet
