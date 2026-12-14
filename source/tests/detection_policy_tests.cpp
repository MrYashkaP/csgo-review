#include "skeet/lagcomp/resolver_detection.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>
using namespace skeet::lagcomp;
static void check(bool ok,const char* text) {if (!ok) {std::fprintf(stderr,"FAIL: %s\n",text);std::exit(1);}}
int main() {
    LagTimeline packets{};float now=0;
    ResolverDetectionState state{};
    const auto step=[&](int ticks,float delta,float pitch=0.f) {
        now+=float(ticks)/64.f;
        return update_resolver_detection(state,{ticks,1.f/64,delta,0,pitch,packets,true,now});
    };
    check(!step(4,100),"one yaw/choke packet is insufficient");
    check(!step(4,100),"two yaw/choke packets are insufficient");
    const auto before=state.yaw_duration_1c0;
    check(!step(1,0) && state.yaw_duration_1c0>0 && state.yaw_duration_1c0<before,"one unchoked packet decays rather than resets evidence");
    step(4,100);step(4,100);
    check(state.enabled && now<1.2f,"separated supporting samples can activate before legacy continuous-choke delay");
    check(state.selection.attempt_by_mode[1]==0 && state.selection.attempt_by_mode[2]==0,"activation does not force a raw-eye-derived yaw attempt");
    state={};now=0;
    for (unsigned i=0;i<100;++i) step(4,0,89);
    check(!state.enabled,"looking down with choke is insufficient without yaw evidence");
    state={};now=0;step(14,100,89);
    check(!state.enabled,"one long choked packet cannot count as multiple observations");
    state={};now=0;step(4,100);step(4,100);now+=3;step(4,100);
    check(!state.enabled && state.signal_samples<=1.01f,"stale observations cannot complete a new activation");
    const auto samples=state.signal_samples;
    update_resolver_detection(state,{4,1.f/64,100,0,89,packets,true,now});
    check(state.signal_samples==samples,"duplicate observation time cannot inflate evidence");
    check(!update_resolver_detection(state,{4,std::numeric_limits<float>::quiet_NaN(),100,0,89,packets,true,now+1}),"invalid timing cannot activate detector");
    check(state.signal_samples==0,"invalid timing clears accumulated evidence");
    ResolverDetectionState legacy{};
    for (unsigned i=0;i<8;++i) {update_resolver_detection(legacy,{4,1.f/64,100,0,0,packets});update_resolver_detection(legacy,{1,1.f/64,0,0,0,packets});}
    check(!legacy.enabled && legacy.yaw_duration_1c0==0,"legacy packet-reset policy remains unchanged when rework is disabled");
    std::puts("PASS: gap-tolerant detection, multiple-observation activation, pitch-only rejection, stale/duplicate/invalid timing and legacy compatibility");
}
