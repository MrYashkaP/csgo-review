#pragma once
#include <cstdint>
namespace skeet::resolver_runtime {
struct MovementPoseHint {
    std::int32_t simulation_tick=-1;
    float pose=0,half_width=180,error=0;
    bool valid=false;
};
}
