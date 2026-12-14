#include "skeet/resolver_runtime/animation_replay.hpp"
#include "skeet/resolver_runtime/layer_evidence.hpp"
#include "skeet/resolver_runtime/snapshot_bank.hpp"
#include "skeet/animation/bone_runtime.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <bit>
#include <future>
#include <chrono>
using namespace skeet;
using namespace skeet::resolver_runtime;
static void check(bool ok,const char* text) {if (!ok) {std::fprintf(stderr,"FAIL: %s\n",text);std::exit(1);}}
template<class T> static T read(const void* p,std::size_t o) {T v;std::memcpy(&v,static_cast<const std::byte*>(p)+o,sizeof v);return v;}
template<class T> static void write(void* p,std::size_t o,const T& v) {std::memcpy(static_cast<std::byte*>(p)+o,&v,sizeof v);}
struct Fixture {
    alignas(16) std::array<std::byte,2048> player{};
    alignas(16) std::array<std::byte,0x348> state{};
    alignas(16) std::array<std::array<std::byte,0x38>,2> layers{};
    float interval=.1f,receive=.1f,time=10,frame_time=.016f,interpolation=.5f;
    std::int32_t frame=100,command=1,tick=100;
    const std::int32_t* previous=nullptr;const std::int32_t* current=nullptr;
    std::uint8_t reset=1,override_flag=0;std::uint8_t* reset_pointer=&reset;
    lagcomp::EntityNetvars offsets{};
    unsigned calls=0,branch_starts=0;bool throw_update=false,resize_layers=false;
    Fixture() {
        offsets.eye_angles=0x10;offsets.simulation_time=0x20;offsets.old_simulation_time=0x24;
        offsets.field_a2a8247f=0x28;offsets.origin=0x30;offsets.player_flags=0x40;
        offsets.velocity=0x50;offsets.duck_amount=0x64;offsets.weapon_handle=0x68;
        offsets.animation_state=0x70;offsets.animation_layers=0x80;offsets.pose_parameters=0x100;
        write(player.data(),0x70,state.data());write(player.data(),0x80,layers.data());write(player.data(),0x8C,std::int32_t(2));
        write(player.data(),0x68,std::uint32_t(42));write(player.data(),0x10,RageVector{10,45,0});
        write(player.data(),0x40,std::uint32_t(1));write(state.data(),0x6C,.7f);write(state.data(),0x10,std::uint32_t(7));
        for (unsigned i=0;i<24;++i) write(player.data(),0x100+i*4,.25f);
        for (auto& layer:layers) {write(layer.data(),0x18,std::uint32_t(2));write(layer.data(),0x20,.2f);write(layer.data(),0x28,.2f);}
    }
    lagcomp::EntityStateRuntime entity() {
        return {offsets,nullptr,nullptr,interval,receive,frame,command,previous,current,nullptr,nullptr,nullptr,&override_flag};
    }
    animation::BoneRuntime bones() {
        animation::BoneRuntimeFields fields{};fields.pose_parameters=0x100;fields.animation_layers_b538bba5=0x80;
        fields.animation_state_3d52a1a7=0x70;fields.origin_2a671b42=0x200;fields.origin_4e66bb34=0x210;
        fields.angles_3b1f6ecc=0x220;fields.angles_f8205eba=0x230;
        fields.model_index_a25d8271=0x300;fields.studio_wrapper_32e4daf1=0x308;
        static const RageTrigonometry trig{[](float a){return std::sin(a);},[](float a){return std::cos(a);}};
        return {fields,nullptr,nullptr,trig};
    }
    AnimationReplayRuntime runtime() {
        return {entity(),{this,[](void* p,void* state,float,float yaw,float pitch,std::int32_t force) {
            auto& f=*static_cast<Fixture*>(p);check(force==1,"forced engine update binding used");
            check(f.frame_time==f.interval && f.interpolation==0,"historical frame time and interpolation installed");
            check(std::fabs(float(f.tick)*f.interval-f.time)<.0001f,"historical tick and time agree");
            auto counter=read<std::uint32_t>(state,0x10);if (counter==7) ++f.branch_starts;
            ++f.calls;write(state,0x10,counter+1);
            const float feet=read<float>(state,0x80);
            write(f.player.data(),0x100+11*4,(feet+60.f)/120.f);
            write(f.player.data(),0x100+7*4,(yaw+180.f)/360.f);
            write(f.player.data(),0x30,RageVector{30,0,0});
            for (auto& layer:f.layers) {write(layer.data(),0x20,std::fabs(feet)/120.f);write(layer.data(),0x2C,.1f);}
            write(state,0x6C,f.time);write(state,0x78,pitch);
            if (f.resize_layers) write(f.player.data(),0x8C,std::int32_t(3));
            if (f.throw_update) throw std::runtime_error("injected engine exception");
        }},&time,&frame_time,&frame,&reset_pointer,&tick,&interpolation};
    }
    lagcomp::LagRecord record() {
        lagcomp::LagRecord r{};r.header.simulation_tick=10;r.header.origin={30,0,0};r.header.velocity={100,0,0};
        r.header.eye_pitch=20;r.header.player_history_1ac=std::bit_cast<std::uint32_t>(90.f);r.header.player_flags=1;r.header.duck_amount=.8f;
        return r;
    }
};
static void isolated_replay() {
    Fixture f;auto bones=f.bones();auto runtime=f.runtime();auto seed=capture_animation_replay(f.player.data(),f.offsets,nullptr,&bones);
    check(bool(seed),"historical seed captured");auto record=f.record();
    const auto player=f.player;const auto state=f.state;const auto layers=f.layers;
    for (float yaw:{30.f,-30.f}) {
        {
            AnimationReplayScope scope(runtime,f.player.data(),bones);float actual=0,error=0;
            check(scope.replay(*seed,record,yaw,actual,error),"engine branch replay succeeds");
            check(actual==yaw && std::isfinite(error),"engine output and overlay residual retained");
            check(read<std::uint32_t>(f.state.data(),0x10)==10,"three historical ticks simulated");
            check(std::fabs(read<float>(f.player.data(),0x100+11*4)-(yaw+60)/120)<.0001f,"engine-produced body pose remains installed for bone build");
        }
        check(f.player==player && f.state==state && f.layers==layers,"all tracked entity, state, poses and full layers restored per branch");
        check(f.time==10 && f.frame_time==.016f && f.frame==100 && f.tick==100 && f.interpolation==.5f && f.reset==1 && f.override_flag==0,"all replay clock/reset globals restored");
    }
    check(f.calls==6 && f.branch_starts==2,"branches start from identical seed without predecessor contamination");
    f.throw_update=true;bool caught=false;
    try {AnimationReplayScope scope(runtime,f.player.data(),bones);float a,e;scope.replay(*seed,record,30,a,e);}
    catch (const std::runtime_error&) {caught=true;}
    check(caught && f.player==player && f.state==state && f.layers==layers && f.time==10 && f.reset==1,"engine exception rolls back complete tracked state");
    f.throw_update=false;f.resize_layers=true;
    {AnimationReplayScope scope(runtime,f.player.data(),bones);float a,e;check(!scope.replay(*seed,record,30,a,e),"changed layer layout invalidates replay");}
    check(f.player==player && f.state==state && f.layers==layers,"layout change is rolled back");
    f.resize_layers=false;write(f.player.data(),0x68,std::uint32_t(99));const auto calls=f.calls;
    {AnimationReplayScope scope(runtime,f.player.data(),bones);float a,e;check(!scope.replay(*seed,record,30,a,e),"weapon identity mismatch rejected");}
    check(f.calls==calls,"invalid identity never reaches engine update");
    write(f.player.data(),0x68,std::uint32_t(42));write(f.player.data(),0x300,std::int32_t(17));
    {AnimationReplayScope scope(runtime,f.player.data(),bones);float a,e;check(!scope.replay(*seed,record,30,a,e),"changed model rejects historical replay seed");}
    check(f.calls==calls,"changed model never reaches engine update");
}
static void seed_and_layer_evidence() {
    Fixture f;auto seed=capture_animation_replay(f.player.data(),f.offsets,nullptr);HypothesisSnapshotBank bank;
    bank.remember_replay(42,seed);check(!bank.find(42),"replay seed alone is not fabricated numeric capture");
    HypothesisInput input{};input.interval=.1f;bank.remember(42,input);
    check(bank.find(42) && bank.find(42)->replay==seed,"numeric capture preserves earlier replay seed");
    check(!bank.replay_seed(41),"missing historical snapshot is not replaced by current state");
    lagcomp::LagRecord record{};record.alternative_count=7;
    for (unsigned i=0;i<7;++i) store_layer_residual(record.alternatives[i],i==5 ? .1f : 1.f);
    check(animation_prior(record,1)==5,"distinct measured layer residual supplies scheduling prior");
    lagcomp::LagRecord copy{};lagcomp::copy_lag_record(copy,record);
    check(animation_prior(copy,1)==5,"record copy retains replay residual metadata");
    store_layer_residual(record.alternatives[3],.1f);
    check(animation_prior(record,1)==1,"tied layer residual never claims a unique prior");
    record.alternatives[6].padding={};check(animation_prior(record,1)==1,"incomplete replay set cannot supply an animation prior");
}
static void replay_cache() {
    Fixture f;auto bones=f.bones();auto runtime=f.runtime();
    auto seed=capture_animation_replay(f.player.data(),f.offsets,nullptr,&bones);auto record=f.record();
    ReplayBuildKey key;key.words[0]=10;
    for (unsigned repeat=0;repeat<20;++repeat) {
        std::lock_guard lock(seed->builds.mutex);
        if (const auto* cached=seed->builds.find(key)) {
            check(layer_residual(cached->alternatives[6])>=0,"cache retains complete replay residuals");
            continue;
        }
        ReplayBuildResult result;result.key=key;
        for (unsigned i=0;i<7;++i) {
            AnimationReplayScope scope(runtime,f.player.data(),bones);float actual,error;
            check(scope.replay(*seed,record,float(i)*10-30,actual,error),"cold cached workload replays all candidates");
            store_layer_residual(result.alternatives[i],error);result.movement_poses[i]=read<float>(f.player.data(),0x100+7*4);
        }
        seed->builds.store(std::move(result));
    }
    check(f.calls==21 && seed->builds.hits==19 && seed->builds.misses==1,"twenty identical seven-way requests replay once instead of twenty times");
    ReplayBuildKey changed=key;changed.words[1]=1;
    {std::lock_guard lock(seed->builds.mutex);check(!seed->builds.find(changed),"changed replay inputs cannot reuse cached result");}
    write(f.player.data(),0x68,std::uint32_t(99));
    check(!animation_replay_identity_matches(*seed,f.player.data(),f.offsets,bones),"cached results reject changed live identity");
}
static void residual_discrimination() {
    std::array<LayerResidualProfile,7> profiles{};std::array<float,7> scores{};
    for (unsigned i=0;i<7;++i) {
        profiles[i].valid=(std::uint64_t(1)<<52)-1;
        profiles[i].errors.fill(.7f);profiles[i].errors[6*4+1]=float(i)*.03f;
    }
    check(discriminative_layer_scores(profiles,scores),"one informative overlay remains measurable among thirteen");
    check(std::fabs(scores[1]-scores[0]-.03f)<1e-5f,"constant unrelated overlays cannot dilute candidate separation");
    lagcomp::LagRecord record{};record.alternative_count=7;
    for (unsigned i=0;i<7;++i) store_layer_residual(record.alternatives[i],scores[i]);
    check(animation_prior(record,1)==0,"informative layer separation reaches the actual scheduling prior");
    for (auto& profile:profiles) profile.errors.fill(.7f);
    check(!discriminative_layer_scores(profiles,scores),"equal residuals provide no candidate discrimination");
    profiles[0].errors[0]=std::numeric_limits<float>::quiet_NaN();
    check(!discriminative_layer_scores(profiles,scores),"invalid channels cannot manufacture a prior");
}
static void owned_bone_composition() {
    animation::CapturedBonePose pose;pose.count=3;pose.mask=0x80300;
    pose.root.rows[0][0]=pose.root.rows[1][1]=pose.root.rows[2][2]=1;pose.root.rows[0][3]=10;
    for (unsigned i=0;i<3;++i) {pose.flags[i]=0x80300;pose.parents[i]=std::int32_t(i)-1;pose.positions[i]={1,0,0};pose.rotations[i]={0,0,0,1};}
    for (unsigned i=0;i<19;++i) pose.hitbox_bones[i]=i%3;
    HitboxMatrices matrices{};
    check(animation::compose_captured_hitboxes(pose,matrices),"owned local poses compose without engine state");
    check(matrices[0].rows[0][3]==11 && matrices[1].rows[0][3]==12 && matrices[2].rows[0][3]==13,"owned hierarchy and hitbox projection preserve transforms");
    std::unique_lock engine_lock(engine_replay_mutex());
    auto independent=std::async(std::launch::async,[pose] {HitboxMatrices output{};return animation::compose_captured_hitboxes(pose,output);});
    const bool ready=independent.wait_for(std::chrono::seconds(1))==std::future_status::ready;
    engine_lock.unlock();
    check(independent.get() && ready,"owned bone composition progresses while another thread owns the engine clock lock");
    const auto original=matrices;pose.hitbox_bones[18]=200;
    check(!animation::compose_captured_hitboxes(pose,matrices) && std::memcmp(&original,&matrices,sizeof matrices)==0,"invalid captured projection fails without partial publication");
}
int main() {isolated_replay();seed_and_layer_evidence();replay_cache();residual_discrimination();owned_bone_composition();std::puts("PASS: historical replay, cache, informative residuals and engine-independent owned bone composition");}
