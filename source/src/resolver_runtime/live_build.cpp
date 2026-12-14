#include "skeet/resolver_runtime/build.hpp"
#include "skeet/resolver_runtime/build_validation.hpp"
#include "skeet/animation/bone_runtime.hpp"
#include "skeet/animation/record_pose_scope.hpp"
#include "skeet/lagcomp/records.hpp"
#include "skeet/resolver_runtime/animation_replay.hpp"
#include "skeet/resolver_runtime/layer_evidence.hpp"
#include <optional>
#include <bit>

namespace skeet::resolver_runtime {
std::uint32_t build_hypotheses(lagcomp::LagRecord& record, const HypothesisInput& input,
                               void* player, const animation::BoneRuntime& runtime, bool strict) {
    record.header.flags &= ~0x80u;
    record.alternative_count=3;
    record.header.consensus_mask=0;
    if (!player || record.header.simulation_tick < 0) return 0;
    auto parameters = input;
    parameters.record_flags = record.header.flags;
    parameters.velocity_x = record.header.velocity[0];
    parameters.velocity_y = record.header.velocity[1];
    parameters.velocity_z = record.header.velocity[2];
    parameters.duck_amount = record.header.duck_amount;
    parameters.feet_yaw = record.header.animation_yaw;
    parameters.eye_yaw = std::bit_cast<float>(record.header.player_history_1ac);
    parameters.lower_body_yaw = record.header.field_a2a8247f;
    parameters.movement_yaw = record.animation.pose_parameters[7] * 360.0f - 180.0f;
    if (!valid_hypothesis_input(parameters)) return 0;
    const float simulation_time = float(record.header.simulation_tick) * parameters.interval;
    if (!std::isfinite(simulation_time)) return 0;
    const auto hypotheses = solve_expanded_hypotheses(parameters);
    const auto count_to_build=strict ? maximum_candidates : 3;
    ReplayBuildCache* cache=nullptr;
    ReplayBuildKey cache_key;
    if (strict && runtime.replay && input.replay) {
        if (!animation_replay_identity_matches(*input.replay,player,runtime.replay->entity.offsets,runtime)) return 0;
        unsigned n=0;
        const auto add=[&](float value) {cache_key.words[n++]=std::bit_cast<std::uint32_t>(value);};
        cache_key.words[n++]=std::uint32_t(record.header.receive_tick);
        cache_key.words[n++]=std::uint32_t(record.header.simulation_tick);
        cache_key.words[n++]=record.header.player_flags;
        add(record.header.eye_pitch);add(std::bit_cast<float>(record.header.player_history_1ac));
        for (float v:record.header.origin) add(v);
        for (float v:record.header.velocity) add(v);
        add(record.header.duck_amount);add(record.header.field_a2a8247f);add(record.header.weapon_field_6777c9ce);
        add(parameters.interval);cache_key.words[n++]=std::uint32_t(record.animation.layer_count);
        for (const auto& candidate:hypotheses) add(candidate.yaw);
        cache=&input.replay->builds;
        std::lock_guard cache_guard(cache->mutex);
        if (const auto* cached=cache->find(cache_key)) {
            record.alternatives=cached->alternatives;record.alternative_move_pose=cached->movement_poses;
            record.alternative_count=maximum_candidates;record.selected_alternative=1;
            record.header.flags|=0x80u;return maximum_candidates;
        }
    }
    std::array<lagcomp::LagRecordHypothesis, maximum_candidates> staged{};
    std::array<float,maximum_candidates> move_poses{};
    std::array<LayerResidualProfile,maximum_candidates> layer_profiles{};
    std::uint32_t completed = 0;
    for (std::size_t index = 0; index < count_to_build; ++index) {
        auto hypothesis = hypotheses[index];
        if (!valid_hypothesis(hypothesis)) return completed;
        auto& alternative = staged[index];
        float layer_error=0;
        if (strict && runtime.replay) {
            if (!input.replay || record.animation.layer_count!=input.replay->observed.layer_count) return completed;
            animation::CapturedBonePose sampled;
            {
                // Shared clocks and entity mutations are protected only through
                // genuine engine update/pose sampling. No engine pointer escapes.
                AnimationReplayScope replay(*runtime.replay,player,runtime);
                float actual_yaw=0;
                if (!replay.replay(*input.replay,record,hypothesis.yaw,actual_yaw,layer_error,&layer_profiles[index])) return completed;
                const auto poses=runtime.pose_parameters(player);
                hypothesis.yaw=std::remainder(actual_yaw,360.f);
                hypothesis.pose_yaw=poses[11]*120.f-60.f;
                hypothesis.body_pose_parameter=poses[11];hypothesis.move_pose_parameter=poses[7];
                if (!valid_hypothesis(hypothesis)) return completed;
                const animation::BoneRequest request{{0.f,hypothesis.yaw,0.f},record.header.origin,
                    simulation_time,0x80300u,-1,0,false};
                if (!runtime.capture_bone_pose(player,request,sampled)) return completed;
            }
            // Hierarchy composition and hitbox projection use only owned data
            // and may overlap other jobs' serialized engine phase.
            if (!animation::compose_captured_hitboxes(sampled,alternative.matrices)) return completed;
            store_layer_residual(alternative,layer_error);
        } else {
            animation::RecordPoseScope pose(player,record,runtime,true);
            if (!pose.valid()) return completed;
            auto poses=runtime.pose_parameters(player);
            poses[11] = hypothesis.body_pose_parameter;
            poses[7] = hypothesis.move_pose_parameter;
            std::array<Matrix3x4, animation::maximum_bones> matrices{};
            const animation::BoneRequest request{{0.f,hypothesis.yaw,0.f},record.header.origin,
                simulation_time,0x80300u,-1,0,false};
            const bool built=runtime.build_bone_matrices(player,request,matrices);
            if (!built || runtime.select_hitbox_bone_matrices(player,matrices,alternative.matrices)!=19) return completed;
        }
        alternative.state[0] = std::bit_cast<std::uint32_t>(hypothesis.yaw);
        alternative.state[1] = std::bit_cast<std::uint32_t>(hypothesis.pose_yaw);
        move_poses[index]=hypothesis.move_pose_parameter;
        if (!complete_hitbox_matrices(19, alternative.matrices)) return completed;
        ++completed;
    }
    record.alternatives = staged;
    if (strict && runtime.replay) {
        std::array<float,maximum_candidates> scores{};
        (void)discriminative_layer_scores(layer_profiles,scores);
        for (unsigned i=0;i<maximum_candidates;++i) store_layer_residual(staged[i],scores[i]);
        record.alternatives=staged;
    }
    record.alternative_move_pose=move_poses;
    record.alternative_count=std::uint32_t(count_to_build);
    record.selected_alternative=1;
    // Never hold the seed cache lock across engine callbacks/global-clock work.
    if (cache) {std::lock_guard cache_guard(cache->mutex);cache->store({cache_key,staged,move_poses});}
    record.header.flags |= 0x80u;
    return completed;
}
} // namespace skeet::resolver_runtime
