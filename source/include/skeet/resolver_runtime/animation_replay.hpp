#pragma once
#include "skeet/animation/entity_update.hpp"
#include "skeet/animation/transaction.hpp"
#include <memory>
#include <mutex>
#include "skeet/resolver_v2/records.hpp"
namespace skeet::animation {struct BoneRuntime;}
namespace skeet::resolver_runtime {
std::recursive_mutex& engine_replay_mutex() noexcept;
struct LayerResidualProfile;
struct ReplayBuildKey {
    std::array<std::uint32_t,32> words{};
    bool operator==(const ReplayBuildKey&) const = default;
};
struct ReplayBuildResult {
    ReplayBuildKey key;
    std::array<lagcomp::LagRecordHypothesis,7> alternatives{};
    std::array<float,7> movement_poses{};
};
class ReplayBuildCache {
    std::array<std::unique_ptr<ReplayBuildResult>,2> entries_{};
    std::size_t next_=0;
public:
    mutable std::mutex mutex;
    std::uint64_t hits=0,misses=0;
    const ReplayBuildResult* find(const ReplayBuildKey& key) {
        for (const auto& entry:entries_) if (entry && entry->key==key) {++hits;return entry.get();}
        ++misses;return nullptr;
    }
    void store(ReplayBuildResult result) {
        entries_[next_]=std::make_unique<ReplayBuildResult>(std::move(result));next_=(next_+1)%entries_.size();
    }
};
struct AnimationReplaySnapshot {
    const void* player=nullptr;
    const void* state_identity=nullptr;
    const void* layers_identity=nullptr;
    std::uint32_t weapon_handle=0;
    const void* model=nullptr;
    std::int32_t model_index=0;
    bool model_checked=false;
    resolver_v2::Continuity continuity=resolver_v2::Continuity::fresh;
    bool previous_pose_seed=false;
    std::int32_t previous_simulation_tick=-1;
    std::array<std::byte,0x348> state{};
    std::array<std::array<std::byte,0x38>,13> layers{};
    std::array<float,24> poses{};
    lagcomp::AnimationState observed{};
    RageVector origin{},velocity{},eyes{};
    float duck=0,lower_body_yaw=0;
    std::uint32_t flags=0;
    mutable ReplayBuildCache builds;
};
std::shared_ptr<const AnimationReplaySnapshot> capture_animation_replay(
    void* player,const lagcomp::EntityNetvars&,const lagcomp::LagRecord* previous,
    const animation::BoneRuntime* bones=nullptr);
bool animation_replay_identity_matches(const AnimationReplaySnapshot&,void*,
                                       const lagcomp::EntityNetvars&,const animation::BoneRuntime&);
struct AnimationReplayRuntime {
    lagcomp::EntityStateRuntime entity;
    animation::AnimationUpdateEngine engine;
    float* current_time;
    float* frame_time;
    std::int32_t* frame;
    std::uint8_t** reset_slot;
    std::int32_t* tick_count=nullptr;
    float* interpolation_amount=nullptr;
};
// Kept alive through bone accumulation: engine-produced poses/layers remain
// installed until the matrices have been built, then all tracked inputs undo.
class AnimationReplayScope {
    std::unique_lock<std::recursive_mutex> lock_;
    const AnimationReplayRuntime& runtime_;
    const animation::BoneRuntime& bones_;
    void* player_;
    void* state_=nullptr;
    void* layers_=nullptr;
    std::int32_t layer_count_=0;
    std::array<std::byte,0x348> saved_state_{};
    std::array<std::array<std::byte,0x38>,13> saved_layers_{};
    std::array<float,24> saved_poses_{};
    animation::MemoryTransaction fields_;
    bool installed_=false;
    std::int32_t saved_tick_=0;
    float saved_interpolation_=0;
public:
    AnimationReplayScope(const AnimationReplayRuntime&,void*,const animation::BoneRuntime&);
    ~AnimationReplayScope();
    bool replay(const AnimationReplaySnapshot&,const lagcomp::LagRecord&,float candidate_yaw,
                float& actual_yaw,float& layer_error,LayerResidualProfile* profile=nullptr);
    AnimationReplayScope(const AnimationReplayScope&)=delete;
};
}
