#include "skeet/resolver_runtime/animation_replay.hpp"
#include "skeet/animation/bone_runtime.hpp"
#include "skeet/resolver_runtime/layer_evidence.hpp"
#include <bit>
#include <cmath>
#include <cstring>
#include <algorithm>
#include "skeet/resolver_v2/records.hpp"
#include "skeet/resolver_runtime/evidence_record.hpp"
namespace skeet::resolver_runtime {
namespace {
std::recursive_mutex replay_mutex;
template<class T> T read(const void* p,std::ptrdiff_t offset) {T value;std::memcpy(&value,static_cast<const std::byte*>(p)+offset,sizeof value);return value;}
template<class T> void write(void* p,std::ptrdiff_t offset,const T& value) {std::memcpy(static_cast<std::byte*>(p)+offset,&value,sizeof value);}
bool finite(const RageVector& value) {return std::all_of(value.begin(),value.end(),[](float x){return std::isfinite(x);});}
}
std::recursive_mutex& engine_replay_mutex() noexcept {return replay_mutex;}
bool animation_replay_identity_matches(const AnimationReplaySnapshot& seed,void* player,
                                       const lagcomp::EntityNetvars& f,const animation::BoneRuntime& bones) {
    if (!player || seed.player!=player || read<const void*>(player,f.animation_state)!=seed.state_identity ||
        read<std::uint32_t>(player,f.weapon_handle)!=seed.weapon_handle) return false;
    const auto* descriptor=static_cast<const std::byte*>(player)+f.animation_layers;
    if (read<const void*>(descriptor,0)!=seed.layers_identity || read<std::int32_t>(descriptor,0xC)!=seed.observed.layer_count) return false;
    return !seed.model_checked || (read<const void*>(player,bones.fields.studio_wrapper_32e4daf1)==seed.model &&
        read<std::int32_t>(player,bones.fields.model_index_a25d8271)==seed.model_index);
}
std::shared_ptr<const AnimationReplaySnapshot> capture_animation_replay(
    void* player,const lagcomp::EntityNetvars& fields,const lagcomp::LagRecord* previous,
    const animation::BoneRuntime* bones) {
    std::lock_guard lock(replay_mutex);
    if (!player) return {};
    const auto* state=read<const void*>(player,fields.animation_state);
    const auto* descriptor=static_cast<const std::byte*>(player)+fields.animation_layers;
    const auto count=read<std::int32_t>(descriptor,0xC);
    const auto* layers=read<const std::byte*>(descriptor,0);
    if (!state || !layers || count<=0 || count>13) return {};
    const resolver_v2::Observation current_observation{
        0,
        read<RageVector>(player,fields.origin),read<RageVector>(player,fields.velocity),
        read<RageVector>(player,fields.eye_angles)[0],read<RageVector>(player,fields.eye_angles)[1],
        read<float>(player,fields.duck_amount),(read<std::uint32_t>(player,fields.player_flags)&1u)!=0};
    // The capture API does not supply a tick interval. Validate identity/pose
    // fields here; real gap and tick checks belong to the replay plan, where
    // the actual server interval is available. Never assume a 64-tick server.
    if (!resolver_v2::valid(current_observation)) return {};
    auto result=std::make_shared<AnimationReplaySnapshot>();
    if (previous && (!resolver_v2::valid(resolver_observation(*previous)) ||
                     previous->animation.layer_count!=count)) {
        result->continuity=resolver_v2::Continuity::reset;
        previous=nullptr;
    }
    result->previous_pose_seed=previous!=nullptr;
    result->previous_simulation_tick=previous ? previous->header.simulation_tick : -1;

    result->player=player;result->state_identity=state;result->layers_identity=layers;
    result->weapon_handle=read<std::uint32_t>(player,fields.weapon_handle);
    if (bones) {
        result->model_checked=true;
        result->model=read<const void*>(player,bones->fields.studio_wrapper_32e4daf1);
        result->model_index=read<std::int32_t>(player,bones->fields.model_index_a25d8271);
    }
    std::memcpy(result->state.data(),state,result->state.size());
    std::memcpy(result->layers.data(),layers,std::size_t(count)*0x38);
    lagcomp::AnimationState current{};animation::capture_entity_animation(current,player,fields);
    result->observed=current;result->poses=current.pose_parameters;
    result->origin=previous ? previous->header.origin : read<RageVector>(player,fields.origin);
    result->velocity=previous ? previous->header.velocity : read<RageVector>(player,fields.velocity);
    result->eyes=previous ? RageVector{previous->header.eye_pitch,std::bit_cast<float>(previous->header.player_history_1ac),0} : read<RageVector>(player,fields.eye_angles);
    result->duck=previous ? previous->header.duck_amount : read<float>(player,fields.duck_amount);
    result->lower_body_yaw=previous ? previous->header.field_a2a8247f : read<float>(player,fields.field_a2a8247f);
    result->flags=previous ? previous->header.player_flags : read<std::uint32_t>(player,fields.player_flags);
    if (previous && previous->animation.layer_count==count) {
        result->poses=previous->animation.pose_parameters;
        for (int i=0;i<count;++i)
            std::memcpy(result->layers[std::size_t(i)].data()+0x14,previous->animation.layers[std::size_t(i)].words.data(),7*4);
    }
    if (!finite(result->origin) || !finite(result->velocity) || !finite(result->eyes) ||
        !std::isfinite(result->duck) || !std::isfinite(result->lower_body_yaw)) return {};
    for (float pose:result->poses) if (!std::isfinite(pose)) return {};
    return result;
}
AnimationReplayScope::AnimationReplayScope(const AnimationReplayRuntime& runtime,void* player,
                                           const animation::BoneRuntime& bones)
    : lock_(replay_mutex),runtime_(runtime),bones_(bones),player_(player) {
    if (!player || !runtime.engine.update_state || !runtime.current_time || !runtime.frame_time || !runtime.frame) return;
    const auto& f=runtime.entity.offsets;
    state_=read<void*>(player,f.animation_state);
    auto* descriptor=static_cast<std::byte*>(player)+f.animation_layers;
    layers_=read<void*>(descriptor,0);layer_count_=read<std::int32_t>(descriptor,0xC);
    if (!state_ || !layers_ || layer_count_<=0 || layer_count_>13) return;
    std::memcpy(saved_state_.data(),state_,saved_state_.size());
    std::memcpy(saved_layers_.data(),layers_,std::size_t(layer_count_)*0x38);
    std::memcpy(saved_poses_.data(),static_cast<std::byte*>(player)+f.pose_parameters,sizeof saved_poses_);
    const auto word=[&](std::ptrdiff_t offset) {if (offset>0) fields_.remember(reinterpret_cast<std::uint32_t*>(static_cast<std::byte*>(player)+offset));};
    const auto vector=[&](std::ptrdiff_t offset) {if (offset>0) fields_.remember(reinterpret_cast<RageVector*>(static_cast<std::byte*>(player)+offset));};
    vector(f.origin);vector(f.velocity);vector(f.eye_angles);
    for (auto offset:{f.simulation_time,f.old_simulation_time,f.player_flags,f.duck_amount,f.field_a2a8247f,
                     f.weapon_handle,f.transform_guard_49d93e62,f.recent_bone_counter,f.last_bone_setup_time,
                     f.field_0471e13c,f.effects_bb78dc43,f.field_432b1f5b,f.field_0d560fac}) word(offset);
    vector(bones.fields.origin_2a671b42);vector(bones.fields.origin_4e66bb34);
    vector(bones.fields.angles_3b1f6ecc);vector(bones.fields.angles_f8205eba);
    word(bones.fields.entity_flags_83a6cf2b);
    fields_.remember(reinterpret_cast<void**>(static_cast<std::byte*>(player)+f.animation_state));
    fields_.remember(reinterpret_cast<void**>(descriptor));
    fields_.remember(reinterpret_cast<std::int32_t*>(descriptor+0xC));
    fields_.remember(runtime.current_time);fields_.remember(runtime.frame_time);fields_.remember(runtime.frame);
    if (runtime.reset_slot) {fields_.remember(runtime.reset_slot);if (*runtime.reset_slot) fields_.remember(*runtime.reset_slot);}
    if (runtime.entity.transform_override) fields_.remember(runtime.entity.transform_override);
    if (f.bone_accessor) {word(f.bone_accessor+4);word(f.bone_accessor+8);}
    if (runtime.tick_count) saved_tick_=*runtime.tick_count;
    if (runtime.interpolation_amount) saved_interpolation_=*runtime.interpolation_amount;
    installed_=true;
}
AnimationReplayScope::~AnimationReplayScope() {
    if (!installed_) return;
    std::memcpy(state_,saved_state_.data(),saved_state_.size());
    std::memcpy(layers_,saved_layers_.data(),std::size_t(layer_count_)*0x38);
    std::memcpy(static_cast<std::byte*>(player_)+runtime_.entity.offsets.pose_parameters,saved_poses_.data(),sizeof saved_poses_);
    if (runtime_.tick_count) *runtime_.tick_count=saved_tick_;
    if (runtime_.interpolation_amount) *runtime_.interpolation_amount=saved_interpolation_;
}
bool AnimationReplayScope::replay(const AnimationReplaySnapshot& seed,const lagcomp::LagRecord& record,
                                 float candidate_yaw,float& actual_yaw,float& layer_error,LayerResidualProfile* profile) {
    if (profile) *profile={};
    if (!installed_ || seed.player!=player_ || seed.state_identity!=state_ || seed.layers_identity!=layers_ ||
        seed.observed.layer_count!=layer_count_ || !std::isfinite(candidate_yaw)) return false;
    const auto& f=runtime_.entity.offsets;
    if (read<std::uint32_t>(player_,f.weapon_handle)!=seed.weapon_handle) return false;
    if (seed.model_checked && (read<const void*>(player_,bones_.fields.studio_wrapper_32e4daf1)!=seed.model ||
        read<std::int32_t>(player_,bones_.fields.model_index_a25d8271)!=seed.model_index)) return false;
    if (!resolver_v2::valid(resolver_observation(record))) return false;
    const float interval=runtime_.entity.interval;
    if (seed.previous_pose_seed) {
        const resolver_v2::Observation previous_observation{seed.previous_simulation_tick,
            seed.origin,seed.velocity,seed.eyes[0],seed.eyes[1],seed.duck,(seed.flags&1u)!=0};
        const auto continuity=resolver_v2::transition(&previous_observation,
            resolver_observation(record),interval);
        if (continuity.kind!=resolver_v2::Continuity::continuous) return false;
    }

    const auto plan=resolver_v2::replay_plan(record.header.simulation_tick,
        read<float>(seed.state.data(),0x6C),interval);
    if (!plan.valid) return false;
    const auto steps=std::int32_t(plan.count);
    const float target=plan.steps[plan.count-1].time;
    const float start=plan.steps[0].time-interval;
    std::memcpy(state_,seed.state.data(),seed.state.size());
    std::memcpy(layers_,seed.layers.data(),std::size_t(layer_count_)*0x38);
    std::memcpy(static_cast<std::byte*>(player_)+f.pose_parameters,seed.poses.data(),sizeof seed.poses);
    write(state_,0x6C,start);
    write(state_,0x80,candidate_yaw);
    const auto base_frame=*runtime_.frame;
    const float target_eye=std::bit_cast<float>(record.header.player_history_1ac);
    for (int step=1;step<=steps;++step) {
        const float fraction=float(step)/float(steps);
        const float time=plan.steps[unsigned(step-1)].time;
        RageVector origin{},velocity{},eyes{};
        for (unsigned axis=0;axis<3;++axis) {
            origin[axis]=seed.origin[axis]+(record.header.origin[axis]-seed.origin[axis])*fraction;
            velocity[axis]=seed.velocity[axis]+(record.header.velocity[axis]-seed.velocity[axis])*fraction;
        }
        const float shot_time=record.header.weapon_field_6777c9ce;
        const float angle_fraction=std::isfinite(shot_time) && shot_time>start && shot_time<=target
            ? (time+.0001f>=shot_time ? 1.f : 0.f) : fraction;
        eyes={seed.eyes[0]+(record.header.eye_pitch-seed.eyes[0])*angle_fraction,
              seed.eyes[1]+std::remainder(target_eye-seed.eyes[1],360.f)*angle_fraction,0};
        if (!finite(origin) || !finite(velocity) || !finite(eyes)) return false;
        write(player_,f.origin,origin);write(player_,f.velocity,velocity);write(player_,f.eye_angles,eyes);
        write(player_,f.simulation_time,time);write(player_,f.old_simulation_time,time-interval);
        write(player_,f.duck_amount,seed.duck+(record.header.duck_amount-seed.duck)*fraction);
        write(player_,f.player_flags,step==steps ? record.header.player_flags : seed.flags);
        write(player_,f.field_a2a8247f,step==steps ? record.header.field_a2a8247f : seed.lower_body_yaw);
        if (runtime_.entity.transform_override) *runtime_.entity.transform_override=1;
        if (runtime_.entity.set_absolute_origin) runtime_.entity.set_absolute_origin(player_,origin);
        *runtime_.current_time=time;*runtime_.frame_time=interval;
        *runtime_.frame=std::bit_cast<std::int32_t>(std::uint32_t(base_frame)+std::uint32_t(step));
        if (runtime_.tick_count) *runtime_.tick_count=record.header.simulation_tick-(steps-step);
        if (runtime_.interpolation_amount) *runtime_.interpolation_amount=0;
        animation::update_animation_state(state_,eyes,{*runtime_.frame,time,interval,nullptr,runtime_.reset_slot},runtime_.engine);
        const auto* descriptor=static_cast<const std::byte*>(player_)+f.animation_layers;
        if (read<void*>(player_,f.animation_state)!=state_ || read<void*>(descriptor,0)!=layers_ ||
            read<std::int32_t>(descriptor,0xC)!=layer_count_) return false;
    }
    actual_yaw=read<float>(state_,0x80);
    if (!std::isfinite(actual_yaw)) return false;
    const auto* poses=reinterpret_cast<const float*>(static_cast<const std::byte*>(player_)+f.pose_parameters);
    for (unsigned i=0;i<24;++i) if (!std::isfinite(poses[i])) return false;
    // Compare engine-produced sequence, weight, cycle and playback rate to the
    // captured network overlay. This is a residual, never a hit probability.
    layer_error=0;unsigned terms=0;
    for (int i=0;i<layer_count_;++i) {
        const auto& observed=seed.observed.layers[std::size_t(i)].words;
        const auto* layer=static_cast<const std::byte*>(layers_)+std::size_t(i)*0x38;
        const float sequence_error=read<std::uint32_t>(layer,0x18)==observed[1] ? 0.f : 1.f;
        if (profile) {profile->errors[terms]=sequence_error;profile->valid|=std::uint64_t(1)<<terms;}
        layer_error+=sequence_error;++terms;
        for (unsigned word:{3u,5u,6u}) {
            const float a=read<float>(layer,0x14+word*4),b=std::bit_cast<float>(observed[word]);
            if (!std::isfinite(a) || !std::isfinite(b)) return false;
            float delta=std::fabs(a-b);
            if (word==6 && a>=0 && a<=1 && b>=0 && b<=1) delta=std::min(delta,1.f-delta);
            if (word==5) delta/=1.f+std::fabs(b);
            if (profile) {profile->errors[terms]=delta;profile->valid|=std::uint64_t(1)<<terms;}
            layer_error+=delta;++terms;
        }
    }
    layer_error/=float(terms);
    return std::isfinite(layer_error);
}
}
