#include "skeet/resolver_runtime/build.hpp"
#include "skeet/resolver_runtime/evidence_record.hpp"
#include "skeet/resolver_runtime/environment_probe.hpp"
#include "skeet/rage_safety.hpp"
#include "skeet/lagcomp/matrix_interpolation.hpp"
#include "skeet/client/player_state.hpp"
#include "skeet/client/history_view_offset.hpp"
#include "skeet/resolver_runtime/consensus.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <cstring>
#include <memory>
using namespace skeet;
using namespace skeet::resolver_runtime;
static void check(bool ok,const char* text) { if (!ok) { std::fprintf(stderr,"FAIL: %s\n",text);std::exit(1); } }
static const RageTrigonometry trig{[](float a){return std::sin(a);},[](float a){return std::cos(a);}};
static HypothesisInput input() { HypothesisInput in{};in.minimum_yaw=-58;in.maximum_yaw=58;in.interval=1.f/64;return in; }
static void candidates_and_storage() {
    const auto in=input();const auto poses=solve_expanded_hypotheses(in);
    check(std::fabs(poses[3].yaw-20.3f)<.01f && std::fabs(poses[4].yaw+20.3f)<.01f,"paired low deltas");
    check(std::fabs(poses[5].yaw-34.8f)<.01f && std::fabs(poses[6].yaw+34.8f)<.01f,"paired intermediate deltas");
    std::array<float,24> parameters{};parameters.fill(.25f);const auto original=parameters;
    animation::BoneEntityState entity{};
    std::array<std::uint32_t,19> flags{},bones{};std::array<std::int32_t,19> parents{};
    flags.fill(0x80300);parents.fill(-1);for (unsigned i=0;i<19;++i) bones[i]=i;
    const animation::BoneModel model{true,1,true,false,false,flags,parents,bones};
    animation::BoneEngine engine{parameters.data(),[](void* context,auto&,const auto&,auto p,auto q,float,std::uint32_t) {
        const auto* values=static_cast<float*>(context);
        for (unsigned i=0;i<19;++i) {p[i]={values[11]*10,values[7]*10,float(i)};q[i]={0,0,0,1};}
    }};
    const RageVector origin{10,20,30};
    HypothesisBuildContext context{entity,model,origin,parameters,engine,trig,true};
    lagcomp::LagRecord record{};record.header.resolver_index=1;record.header.player_flags=1;
    check(build_hypotheses(record,in,context)==7 && record.alternative_count==7,"all seven poses get bone matrices");
    check(parameters==original,"candidate builds restore entity poses");
    check(!std::isfinite(layer_residual(record.alternatives[6])),"algebraic semantic builder never advertises engine replay evidence");
    lagcomp::LagRecord copied{};lagcomp::copy_lag_record(copied,record);
    check(copied.alternative_count==7 && std::memcmp(&copied.alternatives[6].matrices,&record.alternatives[6].matrices,sizeof(HitboxMatrices))==0,"record copy retains extra candidates");
    EvidenceRanker evidence;
    for (int command=1;command<=14;++command) {
        auto choice=evidence.select(0,1,10,7);
        check(evidence.record_trial(0,choice.candidate,command,10,7),"seven-way trial accepted");
    }
    for (int command=20;command<32;++command) check(evidence.observe(0,1u<<5,command,10,7),"extended hit mask accepted");
    select_with_evidence(copied,evidence,10);
    check(selected_candidate(copied)==5 && std::memcmp(&copied.matrices,&record.alternatives[5].matrices,sizeof(HitboxMatrices))==0,"selected intermediate ID matches scan geometry");
    check(copied.animation.pose_parameters[7]==record.alternative_move_pose[5],"selected movement pose agrees with geometry");
    const lagcomp::RotationMath math{trig.sine,trig.cosine,[](float a){return std::acos(a);},[](double y,double x){return std::atan2(y,x);}};
    auto older=record,newer=record;
    older.header.flags|=4;newer.header.flags|=4;
    older.header.simulation_tick=64;newer.header.simulation_tick=128;
    for (auto& candidate:newer.alternatives) candidate.state[0]=std::bit_cast<unsigned>(std::bit_cast<float>(candidate.state[0])+40.f);
    lagcomp::HistoryMatrixScratch scratch{};unsigned output_flags=0;auto interpolated=newer;
    lagcomp::interpolate_history_record(interpolated,newer,older,1.5f,1.f/64,scratch,output_flags,math);
    check(interpolated.alternative_count==7 && (interpolated.header.flags&0x80),"interpolation preserves expanded set");
    check(std::fabs(std::bit_cast<float>(interpolated.alternatives[6].state[0])-(poses[6].yaw+20.f))<.02f,"last candidate interpolates metadata");
    const float yaw=std::atan2(interpolated.alternatives[6].matrices[0].rows[1][0],interpolated.alternatives[6].matrices[0].rows[0][0])*180.f/3.14159265f;
    check(std::fabs(yaw-std::bit_cast<float>(interpolated.alternatives[6].state[0]))<.02f,"extra candidate matrices and yaw remain synchronized");
}
struct UnusedBallistics final : BallisticEngine {
    std::int32_t filter_type(const BallisticFilter&) override {std::abort();}
    void bind_source(const BallisticFilter&,BallisticEntity) override {std::abort();}
    void bind_last_hit(const BallisticFilter&,BallisticEntity) override {std::abort();}
    bool accepts(const BallisticFilter&,BallisticEntity,std::uint32_t) override {std::abort();}
    std::uint32_t point_contents(const BallisticVector&,std::uint32_t,bool) override {std::abort();}
    void trace_ray(const BallisticTraceRequest&,BallisticTrace&) override {std::abort();}
    void clip_ray_to_entity(const BallisticRay&,std::uint32_t,BallisticEntity,BallisticTrace&) override {std::abort();}
    PenetrationSurface surface(std::int16_t) override {std::abort();}
    BallisticEntity entity(std::int32_t) override {std::abort();}
    std::int32_t maximum_clients() override {std::abort();}
    BallisticEntityInfo entity_info(BallisticEntity) override {std::abort();}
    BallisticEntityInfo clip_entity_info(BallisticEntity) override {std::abort();}
    BallisticBreakableInfo breakable_info(BallisticEntity) override {std::abort();}
    BallisticModelInfo model_info(std::int32_t) override {std::abort();}
    std::uint8_t damage_mode(BallisticEntity) override {std::abort();}
    void set_damage_mode(BallisticEntity,std::uint8_t) override {std::abort();}
    bool has_engine_breakable_callback() override {std::abort();}
    bool engine_breakable(BallisticEntity) override {std::abort();}
    BallisticRules rules() override {std::abort();}
};
static void eye_positions() {
    struct Entity {unsigned pad=0;RageVector view;};
    Entity local{0,{1,2,46}},target{0,{-1,0,55}};void* local_pointer=&local;
    struct Trace {unsigned calls=0;RageVector start{},delta{};} trace;
    UnusedBallistics penetration;std::uint8_t rework=1;
    EnvironmentEngine engine{&trace,[](void* context,const EnvironmentTraceRequest& request,BallisticTrace& result) {
        auto& t=*static_cast<Trace*>(context);++t.calls;t.start=request.ray.ray.start;t.delta=request.ray.ray.delta;
        result={};result.fraction=1;
    },nullptr,nullptr,penetration,trig,nullptr,&rework,&local_pointer,offsetof(Entity,view)};
    const auto probe=probe_environment({10,20,100},{110,20,200},engine,&target);
    check(trace.calls==1 && trace.start==RageVector{11,22,146},"probe uses actual crouched local view offset including XY");
    check(probe.target_eye==RageVector{109,20,255} && trace.delta==RageVector{98,-2,109},"probe uses distinct target and elevation offsets");
    target.view[2]=std::numeric_limits<float>::quiet_NaN();trace.calls=0;
    check(!probe_environment({},{},engine,&target).selected && trace.calls==0,"invalid view offset cannot trigger guessed traces");
    local_pointer=nullptr;
    check(!probe_environment({},{},engine,&target).selected,"missing local entity cannot guess eye height");
}
static void seven_pose_consensus() {
    std::array<std::array<RageScanHitbox,1>,7> boxes{};
    RageResolverHitboxes views;views.count=7;
    for (unsigned i=0;i<7;++i) {boxes[i][0].hitgroup=3;boxes[i][0].capsule={{50,0,-1},{50,0,1},2};views[i]=boxes[i];}
    check(rage_point_safe({{},{100,0,0}},3,1,views,{}),"all seven candidates agree");
    boxes[6][0].capsule.first[1]=boxes[6][0].capsule.second[1]=20;
    check(!rage_point_safe({{},{100,0,0}},3,1,views,{}),"intermediate disagreement vetoes three-extreme consensus");
}
struct GuardedHeap {std::size_t size=0;bool freed=false;};
#if defined(_M_IX86) || defined(__i386__)
#define TEST_HEAP_CALL __stdcall
#else
#define TEST_HEAP_CALL
#endif
static void* TEST_HEAP_CALL allocate_owner(void* context,std::uint32_t,std::size_t size) {
    auto& heap=*static_cast<GuardedHeap*>(context);heap.size=size;
    auto* data=static_cast<unsigned char*>(std::malloc(size+32));check(data,"test heap allocation");
    std::memset(data+size,0xA5,32);return data;
}
static unsigned char TEST_HEAP_CALL free_owner(void* context,std::uint32_t,void* raw) {
    auto& heap=*static_cast<GuardedHeap*>(context);auto* data=static_cast<unsigned char*>(raw);
    for (unsigned i=0;i<32;++i) check(data[heap.size+i]==0xA5,"expanded fallback stays inside allocation");
    heap.freed=true;std::free(raw);return 1;
}
static void owner_allocation() {
    GuardedHeap heap;
    {
        auto cache=std::make_unique<client::PlayerStateCache>(engine::JobMemory{allocate_owner,free_owner,&heap,nullptr});
        auto* owner=cache->get(2);check(owner,"source owner allocation");
        check(heap.size>=sizeof(client::NativePlayerStateLayout)+16,"allocation covers expanded owner and header");
        owner->fallback.alternatives[6].matrices[18].rows[2][3]=123;
        owner->fallback.alternative_move_pose[6]=.5f;
    }
    check(heap.freed,"expanded owner is released");
}
static void view_offset_recipe() {
    engine::NativeOffsetGlobals globals;
    std::uint32_t encoded=0x13579BDFu;
    // Recipe order is xor-key identity, pointer identity, addend, salt.
    // Use different keys to catch confusing the first identity with the second.
    globals.pointers[0x43468A34u]=&encoded;
    globals.keys[0x43468C00u]=encoded^0xC246315Eu^0x108u;
    check(client::decode_history_view_offset(globals)==0x108,"production history view-offset lookup uses pointer identity, not xor-key identity");
    globals.keys[0x43468C00u]=encoded^0xC246315Eu^0x118u;
    check(client::decode_history_view_offset(globals)==0x118,"view-offset lookup reads the live decoded recipe");
}
static void ray_downranking() {
    EvidenceRanker ranker;
    check(ranker.observe_unconfirmed_ray(0,0b0001011,1,10,7),"measured compatible pose set accepted");
    auto choice=ranker.select(0,0,10,7);
    check(choice.candidate==2 && !choice.informed,"overlapping missed poses are temporarily bypassed together");
    check(!ranker.observe_unconfirmed_ray(0,1,1,10,7),"duplicate ray event rejected");
    check(!ranker.observe_unconfirmed_ray(0,128,2,10,7),"out-of-range mask rejected");
    check(!ranker.observe_unconfirmed_ray(0,1,2,9,7),"backward ray time rejected");
    check(ranker.select(0,0,10.6f,7).candidate==2,"ray hint survives slow firing cadence");
    check(ranker.select(0,0,12.1f,7).candidate==0,"ray hint expires without deleting a hypothesis");
    for (int i=2;i<=13;++i) ranker.observe(0,1,i,11,7);
    check(ranker.select(0,0,11,7).informed,"unique confirmed support retained");
    ranker.observe_unconfirmed_ray(0,1,14,11.3f,7);
    check(ranker.select(0,0,11.3f,7).candidate!=0,"one qualified ray miss can release a supported lock");
    ranker.observe(0,1,0,11.3f,7);
    check(ranker.select(0,0,11.3f,7).candidate!=0,"older reordered hit cannot clear newer ray penalty");
    ranker.observe(0,1,15,11.4f,7);
    check(ranker.select(0,0,11.4f,7).candidate==0,"new confirmed hit supersedes temporary ray penalty");
}
static void supported_consensus() {
    EvidenceRanker model;lagcomp::LagRecord record{};
    record.alternative_count=7;record.selected_alternative=5;record.header.flags=0x80;
    record.header.resolver_index=1;record.header.player_flags=1;
    check(model.consensus_mask(0,10,7)==127,"cold consensus retains every candidate");
    model.observe(0,1u<<5,1,10,7);
    check(!model.select(0,5,10,7).informed,"one hit does not claim informed certainty");
    check(model.consensus_mask(0,10,7)==127,"one hit retains geometry uncertainty");
    check(requires_pose_consensus(true,record,model,10),"one hit is not certified pose knowledge");
    for (int command=2;command<=4;++command) model.observe(0,1u<<5,command,10,7);
    check(model.consensus_mask(0,10,7)==(1u<<5),"repeatable unique support narrows consensus");
    check(!requires_pose_consensus(true,record,model,10),"supported current candidate avoids seven-way veto");
    record.selected_alternative=3;
    check(std::popcount(unsigned(pose_consensus_mask(record,model,10)))==2,"currently selected candidate is always included");
    EvidenceRanker overlap;for (int command=1;command<=4;++command) overlap.observe(0,(1u<<3)|(1u<<5),command,10,7);
    check(overlap.consensus_mask(0,10,7)==((1u<<3)|(1u<<5)),"overlapping hits retain both compatible hypotheses");
    check(model.consensus_mask(0,19,7)==127,"expired support restores full uncertainty");
    EvidenceRanker missed;missed.observe_unconfirmed_ray(0,126,1,10,7);
    check(missed.consensus_mask(0,10,7)==127,"miss evidence alone cannot certify one remaining pose");
    RageScanHitbox box{};box.hitgroup=3;box.capsule={{50,0,-1},{50,0,1},2};
    RageResolverHitboxes views;views.count=1;views[0]=std::span<const RageScanHitbox>(&box,1);
    check(rage_point_safe({{},{100,0,0}},3,1,views,{}),"single supported set can be checked");
    views.count=0;check(!rage_point_safe({{},{100,0,0}},3,1,views,{}),"empty selected set cannot pass consensus");
}
int main() {candidates_and_storage();eye_positions();seven_pose_consensus();owner_allocation();view_offset_recipe();ray_downranking();supported_consensus();std::puts("PASS: expanded resolver, geometric down-ranking and supported-set consensus independent of informed threshold");}
