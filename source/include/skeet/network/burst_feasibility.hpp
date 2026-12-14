#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
namespace skeet::network {
struct BurstFeasibility {
    int required = -1;
    int capacity = 0;
    const char* reason = "invalid_timing";
    bool fits = false;
};
// now is the first GENERATED command's prediction time, after the first shot.
// The result is a forecast, never a substitute for the native readiness query.
inline BurstFeasibility burst_feasibility(float now,float next_primary,float next_player,
                                          float interval,int ammo,int capacity) noexcept {
    BurstFeasibility result;result.capacity=std::max(0,capacity);
    if (!std::isfinite(now)||!std::isfinite(next_primary)||!std::isfinite(next_player)||
        !std::isfinite(interval)||interval<=0||interval>1) return result;
    if (ammo<=0) {result.reason="no_ammunition";return result;}
    const double wait=std::max(0.0,double(std::max(next_primary,next_player))-now);
    const double ticks=std::ceil(wait/double(interval));
    if (!std::isfinite(ticks)||ticks>std::numeric_limits<int>::max()-1.0) return result;
    result.required=int(ticks)+1;
    result.fits=result.required<=result.capacity;
    result.reason=result.fits ? "fits_existing_budget" : "outside_existing_budget";
    return result;
}
}
