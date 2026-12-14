#pragma once
#include "skeet/rage/scanning.hpp"
#include "skeet/rage/scanning_geometry.hpp"
#include "skeet/rage/scanning_chance.hpp"

namespace skeet::rage::scan_detail {
struct Model {
    const void* header = nullptr;
    std::vector<RageLocalHitbox> hitboxes;
    std::vector<std::uint32_t> bones;
};
Model model(void* player, const ScanModelOffsets&);
bool teammate_blocks(const ScanContext&, const RageVector& point);
struct Geometry {
    std::vector<RageScanHitbox> primary;
    std::array<std::vector<RageScanHitbox>, resolver_runtime::maximum_candidates> alternatives;
    std::size_t alternative_count=3;
    std::uint8_t hypothesis_mask=0;
    RageResolverHitboxes views() const noexcept {
        RageResolverHitboxes result;
        result.count=0;
        for (std::size_t i=0;i<alternative_count;++i)
            if (!hypothesis_mask || (hypothesis_mask&(1u<<i))) result[result.count++]=alternatives[i];
        return result;
    }
};
struct ProjectedPoint {
    RageVector position{};
    RageVector direction{};
    std::int32_t hitbox = -1, hitgroup = -1;
    bool found = false;
};
ProjectedPoint project(const ScanContext&, const Geometry&, const RageVector&, float range);
float minimum_multiplier(const ScanPolicy&, std::int32_t health, std::int32_t damage,
                         std::int32_t hitgroup, std::int32_t weapon_id) noexcept;
RageSpreadBasis spread_basis(const RageVector&) noexcept;
RageHitchance normal_chance(const ScanContext&, void* player, const Geometry&,
                            const RageSpreadBasis&, float range, std::int32_t hitgroup,
                            float minimum_multiplier);
void refine(const ScanContext&, const ScanPolicy&, std::int32_t health, void* player,
            BallisticEntity target, const Geometry&, TargetPoint&);
}
