#pragma once
#include <array>
#include <cmath>
#include <cstdint>

namespace skeet::resolver_v2 {
enum class Motion : std::uint8_t { standing, moving, crouched, airborne, crouch_moving, air_crouch };
struct Observation {
    std::int32_t simulation_tick=0;
    std::array<float,3> origin{}, velocity{};
    float pitch=0, yaw=0, duck=0;
    bool grounded=true;
};
inline bool valid(const Observation& observation) noexcept {
    if (observation.simulation_tick<0 || !std::isfinite(observation.pitch) ||
        !std::isfinite(observation.yaw) || !std::isfinite(observation.duck) ||
        observation.duck<0 || observation.duck>1) return false;
    for (float v:observation.origin) if (!std::isfinite(v)) return false;
    for (float v:observation.velocity) if (!std::isfinite(v)) return false;
    return true;
}
inline Motion motion(const Observation& observation) noexcept {
    const bool crouched=observation.duck>.5f;
    if (!observation.grounded) return crouched ? Motion::air_crouch : Motion::airborne;
    const bool moving=std::hypot(observation.velocity[0],observation.velocity[1])>5.f;
    if (crouched) return moving ? Motion::crouch_moving : Motion::crouched;
    return moving ? Motion::moving : Motion::standing;
}
enum class Continuity : std::uint8_t { fresh, continuous, duplicate, reset, invalid };
struct Transition {
    Continuity kind=Continuity::invalid;
    unsigned steps=0;
    bool crossed_motion=false;
};
// Never synthesize samples through a teleport, time reversal, or an unbounded
// packet gap. Slow movement is still movement; speed alone cannot identify a
// remote player's slow-walk key or make their pose authoritative.
inline Transition transition(const Observation* previous,const Observation& current,
                             float interval) noexcept {
    if (!valid(current) || !std::isfinite(interval) || interval<=0 || interval>1)
        return {};
    if (!previous) return {Continuity::fresh,1,false};
    if (!valid(*previous)) return {Continuity::reset,1,false};
    const auto gap=std::int64_t(current.simulation_tick)-previous->simulation_tick;
    if (gap==0) return {Continuity::duplicate,0,false};
    if (gap<0 || gap>64) return {Continuity::reset,1,false};
    float distance_squared=0;
    for (unsigned axis=0;axis<3;++axis) {
        const float delta=current.origin[axis]-previous->origin[axis];
        distance_squared+=delta*delta;
    }
    // A generous velocity-scaled boundary rejects discontinuities without
    // interpreting legitimate high-speed movement as a fixed-distance teleport.
    const auto speed=[](const Observation& value) {
        return std::hypot(std::hypot(value.velocity[0],value.velocity[1]),value.velocity[2]);
    };
    const float maximum=64.f+2.f*float(gap)*interval*std::fmax(speed(current),speed(*previous));
    if (!std::isfinite(distance_squared) || !std::isfinite(maximum) ||
        std::sqrt(distance_squared)>maximum) return {Continuity::reset,1,false};
    return {Continuity::continuous,unsigned(gap),motion(*previous)!=motion(current)};
}
struct ReplayStep { float time=0; std::int32_t tick=0; };
struct ReplayPlan {
    std::array<ReplayStep,64> steps{};
    unsigned count=0;
    bool valid=false;
};
// Engine adapters consume this plan. Integer tick identity owns the clock;
// fractional last-update timestamps never drift intermediate ticks off-grid.
inline ReplayPlan replay_plan(std::int32_t target,float last_update,float interval) noexcept {
    ReplayPlan plan;
    if (target<0 || !std::isfinite(last_update) || !std::isfinite(interval) || interval<=0)
        return plan;
    const float end=float(target)*interval;
    if (!std::isfinite(end) || last_update>end+.0001f) return plan;
    const float start=last_update<=0 || last_update>=end ? end-interval : last_update;
    const float gap=(end-start)/interval;
    if (!std::isfinite(gap) || gap>64.001f) return plan;
    const int count=int(std::ceil(gap-1e-4f));
    if (count<1 || count>64 || std::int64_t(target)-count+1<0) return plan;
    plan.count=unsigned(count);
    for (unsigned i=0;i<plan.count;++i) {
        const auto tick=target-int(plan.count)+1+int(i);
        plan.steps[i]={float(tick)*interval,tick};
    }
    plan.valid=true;
    return plan;
}
} // namespace skeet::resolver_v2
