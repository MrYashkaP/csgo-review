#include "skeet/rage_safety.hpp"
#include "rage_math.hpp"
#include <cmath>

namespace skeet {
bool rage_point_safe(const RageRay& ray, std::int32_t requested_hitgroup, float minimum_multiplier,
                     const RageResolverHitboxes& hypotheses, const RageBoxClipper& clipper) {
    if (hypotheses.size() < 1 || requested_hitgroup < 1 || requested_hitgroup >= 16 ||
        !std::isfinite(minimum_multiplier) || minimum_multiplier < 0) return false;
    float length_squared = 0;
    for (unsigned axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(ray.start[axis]) || !std::isfinite(ray.delta[axis])) return false;
        length_squared += ray.delta[axis] * ray.delta[axis];
    }
    if (!std::isfinite(length_squared) || length_squared < 1e-12f) return false;
    for (const auto& hitboxes : hypotheses)
        if (hitboxes.empty()) return false;
    if (requested_hitgroup != 1) {
        const RageSegment shot{ray.start,
                               {ray.delta[0] + ray.start[0], ray.delta[1] + ray.start[1],
                                ray.delta[2] + ray.start[2]}};
        for (const auto& hitboxes : hypotheses) {
            bool hit = false;
            for (const auto& hitbox : hitboxes) {
                if (!std::isfinite(hitbox.capsule.radius)) return false;
                if (!(hitbox.capsule.radius > 0.0f))
                    continue;
                for (unsigned axis = 0; axis < 3; ++axis)
                    if (!std::isfinite(hitbox.capsule.first[axis]) ||
                        !std::isfinite(hitbox.capsule.second[axis])) return false;
                const float multiplier =
                    rage_detail::hitgroup_multipliers[std::uint32_t(hitbox.hitgroup) & 15U];
                if (!(multiplier > 0) || !(multiplier >= minimum_multiplier))
                    continue;
                const RageSegment axis{hitbox.capsule.first, hitbox.capsule.second};
                if (hitbox.capsule.radius >= rage_segment_distance(axis, shot)) {
                    hit = true;
                    break;
                }
            }
            if (!hit)
                return false;
        }
        return true;
    }
    if (minimum_multiplier > rage_detail::hitgroup_multipliers[1]) return false;
    if (!clipper.clip) return false;
    for (const auto& hitboxes : hypotheses) {
        if (hitboxes.front().hitgroup != 1) return false;
        const auto& head = hitboxes.front().capsule;
        if (!std::isfinite(head.radius) || !(head.radius > 0)) return false;
        for (unsigned axis = 0; axis < 3; ++axis)
            if (!std::isfinite(head.first[axis]) || !std::isfinite(head.second[axis])) return false;
        RageTrace trace;
        if (clipper.clip(clipper.context, ray, hitboxes.front(), trace) < 0)
            return false;
        const float head_fraction = trace.fraction;
        if (!std::isfinite(head_fraction) || head_fraction < 0 || head_fraction > 1) return false;
        for (const auto& hitbox : hitboxes) {
            if (!(hitbox.capsule.radius > 0.0f) || (hitbox.hitgroup != 2 && hitbox.hitgroup != 3))
                continue;
            trace.fraction = 1.0f;
            if (clipper.clip(clipper.context, ray, hitbox, trace) >= 0) {
                if (!std::isfinite(trace.fraction) || trace.fraction < 0 || trace.fraction > 1 ||
                    head_fraction > trace.fraction) return false;
            }
        }
    }
    return true;
}
} // namespace skeet
