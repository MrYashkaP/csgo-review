#include "skeet/resolver_runtime/movement_fit.hpp"
#include "skeet/resolver_runtime/hypotheses.hpp"
#include "skeet/resolver_runtime/evidence_record.hpp"
#include "skeet/client/player_state.hpp"
#include "skeet/lagcomp/history_yaw_side.hpp"
#include <cstdio>
#include <cstdlib>
using namespace skeet::resolver_runtime;
static void check(bool ok,const char* text) {if (!ok) {std::fprintf(stderr,"FAIL: %s\n",text);std::exit(1);}}
int main() {
    check(movement_observation_usable({100,0,0},{0,100,0}),"normal perpendicular strafe is not rejected by a two-degree gate");
    check(movement_observation_usable({100,0,0},{180,0,0}),"ordinary acceleration is not rejected by five-unit delta");
    check(movement_observation_usable({0,0,0},{40,0,0}),"starting motion can provide bounded evidence");
    check(!movement_observation_usable({100,0,0},{-100,0,0}),"near reversal remains unsuitable for endpoint fit");
    check(!movement_observation_usable({100,0,0},{0,0,0}),"stationary endpoint does not invent displacement evidence");
    const auto sharp=fit_movement_pose(-58,58,1,.25f,[](float x,unsigned){return .02f*(x+17)*(x+17);});
    check(sharp.usable && sharp.identified && std::fabs(sharp.pose+17)<.3f,"sharp minimum remains identifiable");
    const auto shallow=fit_movement_pose(-58,58,1,.25f,[](float x,unsigned){return .0005f*(x-12)*(x-12);});
    check(shallow.usable && !shallow.identified && shallow.lower<12 && shallow.upper>12,"bounded shallow minimum retains uncertainty instead of being discarded");
    const auto flat=fit_movement_pose(-58,58,1,.25f,[](float,unsigned){return 0.f;});
    check(!flat.usable && !flat.identified,"fully flat curve supplies no yaw prior");
    const auto ambiguous=fit_movement_pose(-58,58,2,.25f,[](float x,unsigned){return .02f*(x-12)*(x-12);});
    check(!ambiguous.usable,"indistinguishable movement branches remain ambiguous");
    HypothesisInput in{};in.interval=.1f;in.minimum_yaw=-58;in.maximum_yaw=58;
    in.has_movement_hint=true;in.movement_pose_hint=23.7f;in.movement_pose_uncertainty=8;
    const auto candidates=solve_expanded_hypotheses(in);
    bool found=false;
    for (const auto& candidate:candidates) found=found || std::fabs(std::remainder(in.eye_yaw-candidate.yaw,360.f)-23.7f)<.01f;
    check(found,"continuous movement estimate reaches a replay candidate without ternary bucketing");
    check(candidates[0].yaw==58 && candidates[1].yaw==0 && candidates[2].yaw==-58,"movement prior preserves extrema and neutral coverage");
    skeet::lagcomp::LagRecord record{};record.alternative_count=7;record.header.player_flags=1;record.header.flags=0x80;
    record.header.resolver_index=1;const auto context=evidence_context(record);
    record.header.resolver_index=2;check(evidence_context(record)==context,"expanded evidence does not change slot with legacy side mode");
    record.header.resolver_index=3;record.header.player_history_1ac=std::bit_cast<unsigned>(175.f);
    check(evidence_context(record)==context,"raw eye trend does not fragment expanded hit evidence");
    skeet::client::NativePlayerStateLayout native{};skeet::client::PlayerState owner(native);
    owner.history.first=0;owner.history.count=1;owner.history.records[0]=&record;
    record.alternatives[0].state[1]=std::bit_cast<unsigned>(-58.f);record.alternatives[2].state[1]=std::bit_cast<unsigned>(58.f);
    std::uint8_t enabled=1;auto fmod=+[](double a,double b){return std::fmod(a,b);};
    for (unsigned i=0;i<40;++i) {
        native.reference_yaw=i%2 ? 175.f : -175.f;
        skeet::lagcomp::update_history_yaw_side(owner,true,0,enabled,fmod,true,10);
        check(!(native.flags&4u),"unconfirmed eye-jitter jumps cannot toggle body routing");
    }
    for (int i=0;i<12;++i) owner.resolver_evidence.observe(context,1,i,10,7);
    skeet::lagcomp::update_history_yaw_side(owner,true,0,enabled,fmod,true,10);
    check(native.flags&4u,"supported candidate can synchronize physical-side routing");
    owner.resolver_evidence.reset();
    for (int i=0;i<12;++i) owner.resolver_evidence.observe(context,4,i,10,7);
    skeet::lagcomp::update_history_yaw_side(owner,true,0,enabled,fmod,true,10);
    check(!(native.flags&4u),"opposite supported candidate can change routing without an eye-jitter trigger");
    std::puts("PASS: strafe/acceleration eligibility, compatible movement intervals, flat/ambiguous rejection and continuous replay candidate prior");
}
