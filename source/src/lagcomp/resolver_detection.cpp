#include "skeet/lagcomp/resolver_detection.hpp"
#include "skeet/resolver.hpp"
#include <bit>
#include <cmath>
#include <algorithm>

namespace skeet::lagcomp {
namespace {
float normalize(float value) noexcept {
    if (std::isnan(value))
        return 0.0f;
    if (std::fabs(value) > 180.0f) {
        const float turns = round_half_away_from_zero(std::fabs(value / 360.0f)) * 360.0f;
        value = value < 0.0f ? value + turns : value - turns;
    }
    return value;
}
}
bool newest_packet_timing_discontinuity(const LagTimeline& timeline) noexcept {
    if (!timeline.packet_count)
        return false;
    const auto& packet = timeline.packets[timeline.packet_head % 6u];
    const auto last = std::bit_cast<std::int32_t>(std::uint32_t(packet.field_18) - 1u);
    return packet.field_00 < last;
}
bool update_resolver_detection(ResolverDetectionState& state,
                               const ResolverDetectionInput& input) noexcept {
    if (state.enabled)
        return true;
    if (newest_packet_timing_discontinuity(input.packets)) {
        state.enabled = true;
        return true;
    }
    if (input.reworked) {
        const auto clear=[&] {state.yaw_duration_1c0=state.pitch_duration_178=state.signal_samples=0;};
        if (input.simulation_ticks<1 || input.simulation_ticks>64 || !(input.interval>0) ||
            !std::isfinite(input.interval) || !std::isfinite(input.previous_yaw_118) ||
            !std::isfinite(input.observed_yaw_1ac) || !std::isfinite(input.pitch) || !std::isfinite(input.now)) {
            clear();state.last_time=-1;return false;
        }
        float elapsed=std::min(float(input.simulation_ticks)*input.interval,.25f);
        if (input.now>=0) {
            if (state.last_time>=0) {
                const float gap=input.now-state.last_time;
                if (gap<0 || gap>2.f) clear();
                if (gap>0) elapsed=std::max(elapsed,gap);
                if (gap==0) return false;
            }
            state.last_time=input.now;
        }
        const float decay=std::exp2(-elapsed/.5f);
        state.yaw_duration_1c0*=decay;state.pitch_duration_178*=decay;state.signal_samples*=decay;
        const float delta=normalize(input.previous_yaw_118-input.observed_yaw_1ac);
        if (input.simulation_ticks>1 && std::fabs(delta)>40.f) {
            state.yaw_duration_1c0+=std::min(elapsed,.08f);state.signal_samples+=1.f;
        }
        if (input.simulation_ticks>1 && input.pitch>70.f)
            state.pitch_duration_178+=std::min(elapsed,.08f);
        // Packet gaps reduce evidence gradually. Multiple distinct yaw/choke
        // samples are required; pitch alone cannot activate candidate handling.
        if (state.signal_samples>=2.5f && state.yaw_duration_1c0>=.12f &&
            (state.yaw_duration_1c0>=.18f || state.pitch_duration_178>=.05f)) state.enabled=true;
        // Activation is eligibility for analysis, never proof of anti-aim or a
        // reason to force a +/-58-degree initial pose from raw eye angles.
        return state.enabled;
    }
    if (input.simulation_ticks > 1) {
        const auto delta = normalize(input.previous_yaw_118 - input.observed_yaw_1ac);
        const float elapsed = float(input.simulation_ticks) * input.interval;
        if (std::fabs(delta) > 40.0f)
            state.yaw_duration_1c0 += elapsed;
        else
            state.yaw_duration_1c0 = 0.0f;
        if (input.pitch > 70.0f)
            state.pitch_duration_178 += elapsed;
        else
            state.pitch_duration_178 = 0.0f;
    } else
        state.yaw_duration_1c0 = state.pitch_duration_178 = 0.0f;
    if (state.yaw_duration_1c0 > 1.2f || state.pitch_duration_178 > 1.2f) {
        state.yaw_duration_1c0 = state.pitch_duration_178 = 0.0f;
        state.enabled = true;
        if (!state.field_a6) {
            const auto delta = normalize(input.previous_yaw_118 - input.observed_yaw_1ac);
            const std::uint8_t attempt = delta < -30.0f ? 2 : 1;
            state.selection.attempt_by_mode[1] = state.selection.attempt_by_mode[2] = attempt;
            state.selection.status = 0;
        }
    }
    return state.enabled;
}
} // namespace skeet::lagcomp
