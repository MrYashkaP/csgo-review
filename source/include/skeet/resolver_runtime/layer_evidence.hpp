#pragma once
#include "skeet/lagcomp/records.hpp"
#include <cstring>
#include <cmath>
#include <limits>
#include <algorithm>
#include <span>
namespace skeet::resolver_runtime {
struct LayerResidualProfile {
    std::array<float,52> errors{};
    std::uint64_t valid=0;
};
// Normalize by channels that actually discriminate between this candidate set,
// not by the number of unrelated overlays present in the model.
inline bool discriminative_layer_scores(std::span<const LayerResidualProfile> profiles,
                                        std::span<float> scores) noexcept {
    if (profiles.size()<2 || profiles.size()>maximum_candidates || scores.size()<profiles.size()) return false;
    std::fill(scores.begin(),scores.end(),0.f);
    float weight_sum=0;
    for (unsigned channel=0;channel<52;++channel) {
        float low=std::numeric_limits<float>::infinity(),high=-low;
        bool valid=true;
        for (const auto& profile:profiles) {
            const float value=profile.errors[channel];
            valid=valid && (profile.valid&(std::uint64_t(1)<<channel)) && std::isfinite(value) && value>=0;
            low=std::min(low,value);high=std::max(high,value);
        }
        const float range=high-low;
        if (!valid || !(range>1e-4f)) continue;
        // Remove common residuals and bound a channel's contribution. A large
        // unrelated animation discrepancy must not square its own voting weight.
        for (std::size_t i=0;i<profiles.size();++i)
            scores[i]+=std::min(profiles[i].errors[channel]-low,.25f);
        weight_sum+=1.f;
    }
    if (!(weight_sum>0)) return false;
    for (std::size_t i=0;i<profiles.size();++i) scores[i]/=weight_sum;
    return true;
}
inline void store_layer_residual(lagcomp::LagRecordHypothesis& candidate,float error) noexcept {
    constexpr std::uint32_t replayed=0x52504C59;
    std::memcpy(candidate.padding.data(),&error,4);
    std::memcpy(candidate.padding.data()+4,&replayed,4);
}
inline float layer_residual(const lagcomp::LagRecordHypothesis& candidate) noexcept {
    std::uint32_t marker;float error;
    std::memcpy(&marker,candidate.padding.data()+4,4);std::memcpy(&error,candidate.padding.data(),4);
    return marker==0x52504C59 && std::isfinite(error) && error>=0 ? error : std::numeric_limits<float>::infinity();
}
inline std::uint8_t animation_prior(const lagcomp::LagRecord& record,std::uint8_t fallback) noexcept {
    if (record.alternative_count!=maximum_candidates) return fallback;
    float best=std::numeric_limits<float>::infinity(),second=best;std::uint8_t index=fallback;
    for (unsigned i=0;i<maximum_candidates;++i) {
        const float value=layer_residual(record.alternatives[i]);
        if (!std::isfinite(value)) return fallback;
        if (value<best) {second=best;best=value;index=std::uint8_t(i);}
        else second=std::min(second,value);
    }
    // A residual is only a scheduling prior; ties never become pose certainty.
    return second-best>.01f ? index : fallback;
}
}
