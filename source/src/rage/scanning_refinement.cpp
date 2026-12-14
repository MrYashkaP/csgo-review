#include "scanning_detail.hpp"
#include "skeet/anti_aim/targets.hpp"
#include "skeet/rage_safety.hpp"
#include "../rage_point_math.hpp"
#include "../rage_math.hpp"
#include <cmath>
#include <immintrin.h>

namespace skeet::rage::scan_detail {
void refine(const ScanContext& context, const ScanPolicy& policy, std::int32_t health, void* player,
            BallisticEntity target, const Geometry& geometry, TargetPoint& point) {
    const auto original = point.position;
    const auto reference = point.reference_position;
    const auto damage = point.damage;
    const auto shots = rage_detail::shots_to_kill(health, damage);
    const bool is_safe = (point.flags & 1U) != 0;
    const auto bullet_template =
        prepare_target_bullet(context.weapon, context.weapon_item_offset, context.allow_penetration);
    const auto safe_ok = [&](const RageVector& candidate_pos, std::int32_t candidate_hitgroup,
                             std::int32_t candidate_damage) {
        if (!is_safe)
            return true;
        const auto delta = rage_point_detail::subtract(candidate_pos, context.origin);
        const auto axis = rage_point_detail::normalize(
            delta, std::sqrt((delta[0] * delta[0] + delta[1] * delta[1]) + delta[2] * delta[2]));
        const RageVector direction{axis[0] * bullet_template.range,
                                   axis[1] * bullet_template.range,
                                   axis[2] * bullet_template.range};
        const auto min_mult = minimum_multiplier(policy, health, candidate_damage,
                                                 candidate_hitgroup, context.weapon_id);
        return rage_point_safe({context.origin, direction}, candidate_hitgroup, min_mult,
                               geometry.views(), context.box_clipper);
    };
    float fraction = 0.5f;
    auto reference_damage = point.reference_damage;
    bool interpolate = rage_detail::shots_to_kill(health, reference_damage) == shots;
    if (!interpolate) {
        float lower = 0.0f, upper = 1.0f;
        reference_damage = 0;
        auto bullet = bullet_template;
        const auto difference = rage_point_detail::subtract(original, reference);
        for (unsigned iteration = 0; iteration != 4; ++iteration) {
            const auto midpoint = (upper + lower) * 0.5f;
            const RageVector candidate{difference[0] * midpoint + reference[0],
                                       difference[1] * midpoint + reference[1],
                                       difference[2] * midpoint + reference[2]};
            const auto hit = project(context, geometry, candidate, bullet.range);
            bool keep = false;
            if (hit.found &&
                rage_detail::hitgroup_multipliers[std::uint32_t(hit.hitgroup) & 15U] >=
                    rage_detail::hitgroup_multipliers[std::uint32_t(point.hitgroup) & 15U]) {
                anti_aim::TargetTraceFilter native_filter(context.trace_filter_vtable,
                                                          context.trace_entities, 0x600400bU,
                                                          0x600400bU, 1.0f);
                const auto filter = native_filter.binding();
                trace_ballistic_bullet(context.ballistics, context.source, context.origin,
                                       hit.position, filter, bullet);
                if (_mm_cvttss_si32(_mm_set_ss(bullet.damage)) != 0) {
                    const auto info = context.ballistics.entity_info(target);
                    const auto trial = final_bullet_damage(
                        bullet.damage, bullet.armor_ratio,
                        std::bit_cast<std::int32_t>(bullet.reserved), bullet.weapon_id,
                        hit.hitgroup, info.armor, info.helmet);
                    if (trial != 0 && trial >= policy.minimum_damage &&
                        rage_detail::shots_to_kill(health, trial) <= shots &&
                        safe_ok(candidate, hit.hitgroup, trial)) {
                        reference_damage = trial;
                        keep = true;
                    }
                }
            }
            if (keep)
                upper = midpoint;
            else
                lower = midpoint;
        }
        if (upper != 1.0f) {
            fraction = (upper + 1.0f) * 0.5f;
            interpolate = true;
        }
    }
    if (interpolate) {
        RageVector proposed;
        for (std::size_t axis = 0; axis != 3; ++axis)
            proposed[axis] = (original[axis] - reference[axis]) * fraction + reference[axis];
        const auto proposed_damage = _mm_cvttss_si32(_mm_set_ss(
            (float(damage) - float(reference_damage)) * fraction + float(reference_damage)));
        if (safe_ok(proposed, point.hitgroup, proposed_damage)) {
            point.position = proposed;
            point.descriptor_weight *= fraction;
            point.damage = proposed_damage;
        }
    }
    const auto minimum =
        minimum_multiplier(policy, health, point.damage, point.hitgroup, context.weapon_id);
    const auto delta = rage_point_detail::subtract(point.position, context.origin);
    const auto axis = rage_point_detail::normalize(
        delta, std::sqrt((delta[0] * delta[0] + delta[1] * delta[1]) + delta[2] * delta[2]));
    const auto basis = spread_basis(axis);
    const auto chance =
        is_safe
            ? evaluate_scan_safe_hitchance(
                  {context.origin, basis, bullet_template.range, point.hitgroup, minimum,
                   geometry.views()},
                  context.samples, context.box_clipper)
            : normal_chance(context, player, geometry, basis, bullet_template.range, point.hitgroup,
                            minimum);
    point.chance = chance.fraction;
}
}
