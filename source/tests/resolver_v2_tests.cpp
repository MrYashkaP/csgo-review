#include "skeet/resolver_v2/core.hpp"
#include "skeet/resolver_v2/records.hpp"
#include "skeet/resolver_v2/dynamic_rage.hpp"
#include <chrono>
#include "skeet/resolver_v2/impact_ray.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>
using namespace skeet::resolver_v2;
static void check(bool value,const char* message) {
    if (!value) {std::fprintf(stderr,"FAIL: %s\n",message);std::exit(1);}
}
static void records() {
    Observation record;
    check(motion(record)==Motion::standing,"standing isolated");
    record.velocity={20,0,0};check(motion(record)==Motion::moving,"slow grounded movement retained");
    record.duck=1;check(motion(record)==Motion::crouch_moving,"crouched movement isolated");
    record.velocity={};check(motion(record)==Motion::crouched,"stationary crouch isolated");
    record.grounded=false;check(motion(record)==Motion::air_crouch,"air crouch isolated");
    record.duck=0;check(motion(record)==Motion::airborne,"airborne isolated");
    check(transition(nullptr,record,1.f/64).kind==Continuity::fresh,"fresh identity");
    auto next=record;next.simulation_tick=14;next.origin={10,0,0};
    check(transition(&record,next,1.f/64).steps==14,"bounded choke reconstructed");
    next.simulation_tick=65;check(transition(&record,next,1.f/64).kind==Continuity::reset,"large gap resets");
    next.simulation_tick=0;check(transition(&record,next,1.f/64).kind==Continuity::duplicate,"duplicates do not advance");
    next.simulation_tick=1;next.origin={10000,0,0};
    check(transition(&record,next,1.f/64).kind==Continuity::reset,"teleport resets");
    next.duck=std::numeric_limits<float>::quiet_NaN();
    check(transition(&record,next,1.f/64).kind==Continuity::invalid,"nonfinite pose rejected");
    for (float interval:{1.f/64,1.f/128,.1f}) {
        const auto plan=replay_plan(100,100*interval-2.4f*interval,interval);
        check(plan.valid && plan.count==3,"fractional timestamp yields bounded plan");
        for (unsigned i=0;i<plan.count;++i)
            check(plan.steps[i].time==float(plan.steps[i].tick)*interval,"every replay clock is tick aligned");
    }
    check(!replay_plan(100,2,1.f/64).valid,"future seed rejected");
    check(!replay_plan(100,0,std::numeric_limits<float>::infinity()).valid,"invalid interval rejected");
}
static void evidence() {
    Model model;
    for (unsigned count:{3u,7u}) {
        model.reset();
        const auto cold=model.select(0,0,10,count);
        check(std::fabs(cold.support-1.f/float(count))<1e-6f,"cold support matches candidate count");
        for (int command=1;command<=int(count)*2;++command) {
            const auto choice=model.select(0,0,10,count);
            check(choice.candidate==unsigned(command-1)%count,"balanced cold exploration");
            check(model.record_trial(0,choice.candidate,command,10,count),"actual fire recorded");
            check(!model.record_trial(0,choice.candidate,command,10,count),"fire deduplicated");
            check(!choice.informed,"fire alone never creates certainty");
        }
        model.reset();
        model.observe_unconfirmed_ray(0,1,1,10,count);
        check(model.select(0,0,11.4f,count).candidate!=0,"ray hint survives slow weapon interval");
        check(model.consensus_mask(0,11.4f,count)==(1u<<count)-1,"unconfirmed ray does not eliminate geometry");
        check(model.select(0,0,12.1f,count).candidate==0,"bounded ray hint expires");
        model.reset();
        for (int command=1;command<=10;++command) model.observe(0,3,command,10,count);
        check(!model.select(0,0,10,count).informed,"overlapping hits remain ambiguous");
        model.reset();
        for (int command=1;command<=12;++command) model.observe(0,2,command,10,count);
        const auto supported=model.select(0,0,10,count);
        check(supported.informed && supported.candidate==1,"unique matched evidence selects supported candidate");
        check(!model.select(1,0,10,count).informed,"contexts cannot contaminate each other");
        check(!model.select(0,0,19,count).informed,"old hits expire");
    }
    check(model.select(16,0,10).basis==Basis::invalid,"invalid context explicit");
    model.reset();
    const std::array<float,3> poses{-58,0,58}, moved{-30,0,30};
    check(model.align_candidates(0,poses,10),"first candidate identity accepted");
    for (int i=0;i<10;++i) model.observe(0,1,i,10);
    check(model.select(0,0,10).informed,"identity-bound support exists");
    check(model.align_candidates(0,moved,10),"changed candidate geometry accepted");
    check(!model.select(0,0,10).informed,"changed poses cannot reuse old slot evidence");

}
static void event_identity_and_origin() {
    Model model;
    const std::array<float,3> first{-58,0,58},second{-30,0,30};
    check(model.align_candidates(14,first,10),"initial physical candidate set");
    check(model.record_trial(14,2,8515,10),"command 8515 counted once");
    for (unsigned i=0;i<100;++i) {
        check(model.align_candidates(14,(i&1u) ? first : second,10),"alternating candidate set accepted");
        check(!model.record_trial(14,2,8515,10),"same fire identity survives pose reset");
    }
    check(!model.record_trial(3,2,8515,10),"same fire identity survives context change");
    check(model.record_trial(14,2,8516,10),"next command still counted");
    check(model.observe(14,4,8515,10),"hit and fire have independent identities");
    model.align_candidates(14,first,10);
    check(!model.observe(14,4,8515,10),"same hurt cannot re-vote after geometry reset");
    model.reset();check(model.record_trial(14,2,8515,10),"lifecycle reset clears identities");
    const std::array<float,3> source{0,0,64},impact{1000,2,64};
    const auto ray=impact_ray(source,impact);
    check(ray.valid && ray.origin==source,"off-axis impact never rewrites captured firing origin");
    check(std::fabs(ray.direction[0]*ray.direction[0]+ray.direction[1]*ray.direction[1]-1)<1e-6f,"measured ray direction normalized");
    check(!impact_ray(source,source).valid,"zero-length impact unavailable");
}
static void dynamic_policy() {
    dynamic_rage_enabled=1;publish_runtime_options();manual_hit_chance=manual_damage=0;publish_runtime_options();
    const ShotConditions clean{0,0,false,1,7},uncertain{.02f,.02f,true,7,7};
    check(dynamic_hit_chance(uncertain,.3f)==dynamic_hit_chance(clean,.3f),"dispersion and pose ambiguity do not raise the requirement");
    manual_hit_chance=1;publish_runtime_options();check(dynamic_hit_chance(uncertain,.32f)==.32f,"manual chance wins exactly");
    manual_hit_chance=0;publish_runtime_options();
    auto invalid=clean;invalid.spread=std::numeric_limits<float>::quiet_NaN();
    check(dynamic_hit_chance(invalid,.3f)==1,"invalid shot conditions fail conservatively");
    check(dynamic_minimum_damage(37,false)==0,"dynamic damage selects native per-target Auto");
    check(dynamic_minimum_damage(37,true)==37,"damage override hotkey retains value");
    manual_damage=1;publish_runtime_options();check(dynamic_minimum_damage(37,false)==37,"manual damage wins exactly");
    dynamic_rage_enabled=0;publish_runtime_options();check(dynamic_hit_chance(uncertain,.45f)==.45f,"manual mode bypasses policy");
    dynamic_rage_enabled=1;publish_runtime_options();manual_damage=0;publish_runtime_options();
}
static void benchmark() {
    Model model;
    for (int command=0;command<192;++command) model.observe(0,std::uint8_t(1u<<(command%7)),command,10,7);
    constexpr unsigned count=10000;
    unsigned checksum=0;
    const auto start=std::chrono::steady_clock::now();
    for (unsigned i=0;i<count;++i) checksum+=model.select(0,std::uint8_t(i%7),10,7).candidate;
    const auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/count;
    std::printf("{\"scenario\":\"full_ledger_selection\",\"iterations\":%u,\"microseconds_per_selection\":%.3f,\"checksum\":%u}\n",count,us,checksum);
}
int main() {
    records();evidence();event_identity_and_origin();dynamic_policy();benchmark();
    std::puts("PASS: new resolver model, record continuity, integer replay clocks, dynamic policy and overrides");
}
