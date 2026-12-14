#pragma once
#include "skeet/resolver_runtime/evidence_record.hpp"

namespace skeet::resolver_runtime {
inline std::uint8_t pose_consensus_mask(const lagcomp::LagRecord& record,
                                       const EvidenceRanker& evidence,float now) noexcept {
    return evidence.consensus_mask(evidence_context(record),now,
        unsigned(lagcomp::active_hypothesis_count(record))) | std::uint8_t(1u<<selected_candidate(record));
}
inline bool requires_pose_consensus(bool enabled, const lagcomp::LagRecord& record,
                                     const EvidenceRanker& evidence, float now) noexcept {
    if (!enabled || record.header.resolver_index < 1 || record.header.resolver_index > 3)
        return false;
    if (!(record.header.flags & 0x80u)) return true;
    return std::popcount(unsigned(pose_consensus_mask(record,evidence,now)))>1;
}
}
