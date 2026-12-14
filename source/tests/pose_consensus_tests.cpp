#include "skeet/resolver_runtime/consensus.hpp"
#include "skeet/rage/scanning_chance.hpp"
#include "skeet/rage_selection.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace skeet;
static void check(bool value, const char* description) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", description); std::exit(1); }
}
static int clip(void*, const RageRay& ray, const RageScanHitbox& hitbox, RageTrace& trace) {
    return clip_rage_ray_to_capsule(ray, hitbox.capsule, trace);
}
int main() {
    using namespace resolver_runtime;
    EvidenceRanker model;
    lagcomp::LagRecord record{};
    record.header.resolver_index = 1;
    record.header.flags = 0x80;
    record.header.player_flags = 1;
    check(requires_pose_consensus(true, record, model, 10), "unknown pose requires agreement");
    check(!requires_pose_consensus(false, record, model, 10), "configured aggressive mode remains available");
    for (int command = 1; command <= 3; ++command) model.observe(0, 2, command, 10);
    check(!requires_pose_consensus(true, record, model, 10), "supported pose follows existing policy");
    record.header.flags = 0;
    check(requires_pose_consensus(true, record, model, 10), "missing hypotheses cannot pretend to be supported");
    record.header.resolver_index = 0;
    check(!requires_pose_consensus(true, record, model, 10), "non-resolved records retain normal policy");

    const RageRay ray{{0,0,0},{100,0,0}};
    RageBoxClipper clipper{nullptr, clip};
    std::array<std::array<RageScanHitbox, 2>, 3> sets{};
    for (auto& set : sets) {
        set[0].hitgroup = 1; set[0].capsule = {{50,0,-1},{50,0,1},2};
        set[1].hitgroup = 3; set[1].capsule = {{70,0,-1},{70,0,1},2};
    }
    RageResolverHitboxes views{sets[0],sets[1],sets[2]};
    check(rage_point_safe(ray,1,1,views,clipper), "head ray agrees across every pose");
    check(rage_point_safe(ray,3,1,views,clipper), "body ray agrees across every pose");
    sets[2][0].capsule.first[1]=sets[2][0].capsule.second[1]=20;
    sets[2][1].capsule.first[1]=sets[2][1].capsule.second[1]=20;
    check(!rage_point_safe(ray,1,1,views,clipper), "one disagreeing pose rejects head consensus");
    check(!rage_point_safe(ray,3,1,views,clipper), "one disagreeing pose rejects body consensus");
    std::array<RageSpreadSample,32> samples{};
    RageSpreadBasis basis{{1,0,0},{0,1,0},{0,0,1}};
    const auto ordinary = evaluate_rage_hitchance({{},basis,100,sets[0],1,3,1},samples,clipper);
    const auto consensus = rage::evaluate_scan_safe_hitchance({{},basis,100,3,1,views},samples,clipper);
    check(ordinary.fraction==1 && consensus.fraction==0, "100 percent on one pose is not consensus hitchance");
    RagePointScore score{100,3,1,consensus.fraction,0};
    RagePointAdmissionState admission{};
    check(!admit_rage_point(score,{100,10,.5f,false},admission,{},0), "actual consensus chance controls admission");
    views[2]={};
    check(!rage_point_safe(ray,1,1,views,clipper), "empty head set fails without dereferencing front");
    check(!rage_point_safe(ray,3,1,views,clipper), "empty body set fails closed");
    views[2]=sets[2];
    check(!rage_point_safe({{},{}},3,1,views,clipper), "zero length ray rejected");
    check(!rage_point_safe(ray,3,std::numeric_limits<float>::quiet_NaN(),views,clipper), "invalid damage threshold rejected");
    sets[2]=sets[0];
    check(rage_point_safe(ray,1,1,views,clipper), "restored pose restores consensus");
    sets[2][1].capsule={{20,0,-1},{20,0,1},2};
    check(!rage_point_safe(ray,1,1,views,clipper), "nearer body blocks a claimed head hit");
    check(!rage_point_safe(ray,1,1,views,{}), "missing clipper cannot certify head safety");
    std::puts("PASS: uncertainty policy, all-pose geometry, consensus spread chance, actual admission, malformed sets/rays and head occlusion");
}
