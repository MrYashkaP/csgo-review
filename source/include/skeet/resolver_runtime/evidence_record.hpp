#pragma once
#include "skeet/resolver_runtime/evidence.hpp"
#include "skeet/resolver_runtime/attempts.hpp"
#include "skeet/lagcomp/records.hpp"
#include <bit>
#include <algorithm>
#include "layer_evidence.hpp"
#include "skeet/resolver_v2/records.hpp"

namespace skeet::resolver_runtime {
inline bool positive_record_trend(const lagcomp::LagRecord& record) noexcept {
    const float delta = std::bit_cast<float>(record.header.player_history_1ac) -
                        std::bit_cast<float>(record.header.player_history_180);
    return std::isfinite(delta) && std::remainder(delta, 360.0f) > 0;
}
inline resolver_v2::Observation resolver_observation(const lagcomp::LagRecord& record) noexcept {
    return {record.header.simulation_tick,record.header.origin,record.header.velocity,
        record.header.eye_pitch,std::bit_cast<float>(record.header.player_history_1ac),
        record.header.duck_amount,(record.header.player_flags&1u)!=0};
}
inline std::uint8_t evidence_context(const lagcomp::LagRecord& record) noexcept {
    const auto mode = record.header.resolver_index;
    const unsigned base = mode == 1 ? 0 : mode == 2 ? 1 : positive_record_trend(record) ? 2 : 3;
    const auto& velocity = record.header.velocity;
    const unsigned motion = !(record.header.player_flags & 1u) ? 3 :
        record.header.duck_amount > 0.5f ? 2 :
        std::hypot(velocity[0], velocity[1]) > 5.0f ? 1 : 0;
    // Expanded candidate IDs encode physical relative-yaw hypotheses directly.
    // Legacy side/trend routing must not split or swap their hit evidence.
    if (record.alternative_count==maximum_candidates) return std::uint8_t(resolver_v2::motion(resolver_observation(record)));
    return std::uint8_t(base * 4 + motion);
}
inline std::uint8_t candidate_for_attempt(const lagcomp::LagRecord& record,
                                         std::uint8_t attempt) noexcept {
    const auto cycle = attempt % 3;
    if (record.header.resolver_index < 3) {
        constexpr std::uint8_t order[]{1, 2, 0};
        return order[cycle];
    }
    const bool positive = positive_record_trend(record);
    return cycle == 0 ? (positive ? 0 : 2) : cycle == 1 ? (positive ? 2 : 0) : 1;
}
inline std::uint8_t attempt_for_candidate(const lagcomp::LagRecord& record,
                                         std::uint8_t candidate) noexcept {
    for (std::uint8_t i = 0; i < 3; ++i)
        if (candidate_for_attempt(record, i) == candidate) return i;
    if (candidate < lagcomp::active_hypothesis_count(record)) {
        const float pose=std::bit_cast<float>(record.alternatives[candidate].state[1]);
        return attempt_for_candidate(record,pose < 0 ? 0 : 2);
    }
    return 0;
}
inline std::uint8_t selected_candidate(const lagcomp::LagRecord& record) noexcept {
    return record.alternative_count == maximum_candidates && record.selected_alternative < maximum_candidates
        ? std::uint8_t(record.selected_alternative) : candidate_for_attempt(record,record.header.resolver_mode);
}
inline void apply_candidate(lagcomp::LagRecord& record,std::uint8_t candidate) noexcept {
    if (candidate >= lagcomp::active_hypothesis_count(record)) return;
    select_variant(record,attempt_for_candidate(record,candidate));
    const auto& source=record.alternatives[candidate];
    record.matrices=source.matrices;
    record.header.animation_yaw=std::bit_cast<float>(source.state[0]);
    record.animation.pose_parameters[11]=std::clamp((std::bit_cast<float>(source.state[1])+60.f)/120.f,0.f,1.f);
    if (record.alternative_count == maximum_candidates)
        record.animation.pose_parameters[7]=record.alternative_move_pose[candidate];
    record.selected_alternative=candidate;
    if (record.header.consensus_mask) record.header.consensus_mask|=std::uint8_t(1u<<candidate);
}
inline std::array<float,maximum_candidates> record_pose_signature(const lagcomp::LagRecord& record) noexcept {
    std::array<float,maximum_candidates> poses{};
    for (std::size_t i=0;i<lagcomp::active_hypothesis_count(record);++i)
        poses[i]=std::remainder(std::bit_cast<float>(record.alternatives[i].state[0])-
            std::bit_cast<float>(record.header.player_history_1ac),360.f);
    return poses;
}
inline bool observe_record_hit(const lagcomp::LagRecord& record,EvidenceRanker& ranker,
                              std::uint8_t mask,std::int32_t command,float now,float shot_time) noexcept {
    const auto poses=record_pose_signature(record);
    return ranker.observe_geometry_at(evidence_context(record),mask,command,now,shot_time,
        std::span<const float>(poses.data(),lagcomp::active_hypothesis_count(record)));
}
inline bool trial_record_fire(const lagcomp::LagRecord& record,EvidenceRanker& ranker,
                             std::uint8_t candidate,std::int32_t command,float now,float shot_time) noexcept {
    const auto poses=record_pose_signature(record);
    return ranker.trial_geometry_at(evidence_context(record),candidate,command,now,shot_time,
        std::span<const float>(poses.data(),lagcomp::active_hypothesis_count(record)));
}
inline bool observe_record_ray(const lagcomp::LagRecord& record,EvidenceRanker& ranker,
                              std::uint8_t mask,std::int32_t command,float now) noexcept {
    const auto poses=record_pose_signature(record);
    return ranker.ray_geometry(evidence_context(record),mask,command,now,
        std::span<const float>(poses.data(),lagcomp::active_hypothesis_count(record)));
}
inline bool align_record_evidence(const lagcomp::LagRecord& record,const EvidenceRanker& ranker,float now) noexcept {
    const auto poses=record_pose_signature(record);
    const auto count=lagcomp::active_hypothesis_count(record);
    return ranker.align_candidates(evidence_context(record),std::span<const float>(poses.data(),count),now);
}
inline void select_with_evidence(lagcomp::LagRecord& record, const EvidenceRanker& ranker,
                                 float now) noexcept {
    if (!(record.header.flags & 0x80u) || record.header.resolver_index < 1 ||
        record.header.resolver_index > 3) return;
    if (!resolver_v2::valid(resolver_observation(record))) return;
    if (!align_record_evidence(record,ranker,now)) return;
    const auto decision = ranker.select(evidence_context(record),
        animation_prior(record,selected_candidate(record)), now,unsigned(lagcomp::active_hypothesis_count(record)));
    // The selected ID and the matrices used to scan/fire must agree even
    // during cold start, when the decision uses only the existing prior.
    apply_candidate(record,decision.candidate);
    record.header.consensus_mask=ranker.consensus_mask(evidence_context(record),now,
        unsigned(lagcomp::active_hypothesis_count(record))) | std::uint8_t(1u<<decision.candidate);
}
} // namespace skeet::resolver_runtime
