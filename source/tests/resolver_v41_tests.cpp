#include "skeet/resolver_v2/core.hpp"
#include "skeet/resolver_v2/dynamic_rage.hpp"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
using namespace skeet::resolver_v2;
static void check(bool value,const char* text) {
    if (!value) {std::fprintf(stderr,"FAIL: %s\n",text);std::exit(1);}
}
static constexpr std::array<float,3> original{-60,0,60},permuted{60,0,-60};
static void geometry_and_delay() {
    Model model;
    model.align_candidates(0,permuted,10);
    for (int command=1;command<=12;++command)
        check(model.observe_geometry_at(0,1,command,10,10,original),"immutable shot pose accepted");
    check(model.select(0,0,10).candidate==2 && model.select(0,0,10).informed,
        "physical evidence follows its angle across slot permutations");
    // Feedback ingestion must not replace the current candidate arrangement.
    check(model.consensus_mask(0,10)==4,"current geometry remains permuted after old-record feedback");
    model.align_candidates(0,original,10);
    check(model.select(0,2,10).candidate==0,"evidence remaps back without destructive reset");
    const std::array<float,3> unrelated{-30,120,170};
    model.align_candidates(0,unrelated,10);
    check(!model.select(0,0,10).informed,"unrelated physical poses do not inherit support");

    Model delayed,fresh;
    delayed.align_candidates(0,original,10);fresh.align_candidates(0,original,10);
    for (int command=1;command<=3;++command) {
        check(delayed.observe_geometry_at(0,1,command,10,6,original),"delayed confirmation admitted");
        fresh.observe_geometry_at(0,1,command,10,10,original);
    }
    check(!delayed.select(0,0,10).informed && fresh.select(0,0,10).informed,
        "late feedback ages from shot time instead of gaining fresh confidence");
    check(!delayed.observe_geometry_at(0,1,20,10,11,original),"future shot timestamp rejected");
    check(!delayed.observe_geometry_at(0,1,21,10,1,original),"expired shot timestamp rejected");
}
static void ambiguity_and_cache() {
    Model tied;
    const std::array<float,3> equal{0,0,0};
    tied.align_candidates(0,equal,10);
    for (int command=1;command<=6;++command) {
        const auto choice=tied.select(0,0,10);
        check(choice.candidate==unsigned(command-1)%3,"equal signatures still explore fired slots");
        tied.trial_geometry_at(0,choice.candidate,command,10,10,equal);
    }
    Model model;
    const std::array<float,3> compressed{-60,120,170};
    model.align_candidates(0,compressed,10);
    for (int command=1;command<=32;++command)
        model.observe_geometry_at(0,3,command,10,10,original);
    check(!model.select(0,0,10).informed,"losing an ambiguous branch never creates unique evidence");
    check(model.consensus_mask(0,10)==7,"collapsed ambiguous evidence cannot certify one pose");
    const auto before=model.diagnostics();
    for (unsigned i=0;i<100;++i) {model.select(0,0,10);model.consensus_mask(0,10);}
    const auto after=model.diagnostics();
    check(after.cache_hits>=before.cache_hits+200 && after.accepted_hits==before.accepted_hits,
        "same-time selection reuses the summary without inventing observations");
    model.align_candidates(0,original,10);
    model.select(0,0,10);
    check(model.diagnostics().cache_misses>after.cache_misses,"geometry changes invalidate the summary cache");
    check(!model.observe_geometry_at(0,3,1,10,10,original),"dedup survives remapping and cache invalidation");
}
static void concurrent_readers() {
    Model model;model.align_candidates(0,permuted,10);
    std::atomic<bool> valid=true;
    std::thread producer([&] {
        for (int command=1;command<=48;++command)
            if (!model.observe_geometry_at(0,1,command,10,10,original)) valid=false;
    });
    std::thread consumer([&] {
        for (unsigned i=0;i<2000;++i) {
            const auto decision=model.select(0,0,10);
            if (decision.informed && decision.candidate!=2) valid=false;
        }
    });
    producer.join();consumer.join();
    check(valid && model.select(0,0,10).informed && model.select(0,0,10).candidate==2,
        "concurrent feedback and selection preserve immutable geometry");
}
static void history_reset_and_publication() {
    Model model;
    model.record_trial(0,0,8515,10);
    model.reset_history();
    check(!model.record_trial(0,0,8515,10),"history loss cannot replay command 8515");
    check(model.record_trial(0,0,8516,10),"new fire survives history reset");
    check(model.diagnostics().history_resets==1,"history reset distinguished from lifecycle reset");
    std::atomic<bool> valid=true;
    dynamic_rage_enabled=1;manual_hit_chance=0;publish_runtime_options();
    std::thread reader([&] {
        for (unsigned i=0;i<2000;++i) {
            const float value=dynamic_hit_chance({},.37f);
            if (value!=.55f && value!=.37f) valid=false;
        }
    });
    for (unsigned i=0;i<2000;++i) {dynamic_rage_enabled=std::uint8_t(i&1u);publish_runtime_options();}
    reader.join();check(valid,"worker sees complete atomic policy states");
    dynamic_rage_enabled=1;publish_runtime_options();
}
static void policy() {
    dynamic_rage_enabled=1;publish_runtime_options();manual_hit_chance=manual_point_scale=manual_damage=0;publish_runtime_options();
    ShotConditions lethal{.01f,.01f,false,1,7,100,150};
    auto chip=lethal;chip.predicted_damage=20;
    check(dynamic_hit_chance(chip,.8f)>dynamic_hit_chance(lethal,.8f),"chip damage requires greater repeatability");
    auto grounded=lethal;grounded.spread=grounded.inaccuracy=0;
    auto airborne=grounded;airborne.target_airborne=true;
    check(dynamic_hit_chance(grounded,.8f)==dynamic_hit_chance(airborne,.8f),"airborne label alone does not invent dispersion");
    check(dynamic_point_scale(.6f)==1.f,"dynamic point scale selects native Auto");
    manual_point_scale=1;publish_runtime_options();check(dynamic_point_scale(.6f)==.6f,"manual point scale wins exactly");
    manual_hit_chance=1;publish_runtime_options();check(dynamic_hit_chance(chip,.37f)==.37f,"manual hit chance retained exactly");
    manual_hit_chance=manual_point_scale=0;publish_runtime_options();
}
static void benchmark() {
    Model model;model.align_candidates(0,original,10);
    for (int command=0;command<192;++command)
        model.observe_geometry_at(0,std::uint8_t(1u<<(command%3)),command,10,10,original);
    const auto run=[&](bool cached) {
        unsigned checksum=0;
        constexpr unsigned count=2000;
        const auto start=std::chrono::steady_clock::now();
        for (unsigned i=0;i<count;++i)
            checksum+=model.select(0,std::uint8_t(i%3),cached ? 10.f : 10.f+float(i)*.0001f).candidate;
        const auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/count;
        std::printf("{\"scenario\":\"%s\",\"iterations\":%u,\"microseconds_per_selection\":%.4f,\"checksum\":%u}\n",
            cached ? "v4.1_cached" : "v4.1_uncached",count,us,checksum);
    };
    run(true);run(false);
}
int main() {
    geometry_and_delay();ambiguity_and_cache();concurrent_readers();history_reset_and_publication();policy();benchmark();
    std::puts("PASS: v4.1 immutable geometry, remapping, aging, ambiguity, caching, concurrency and dynamic overrides");
}
