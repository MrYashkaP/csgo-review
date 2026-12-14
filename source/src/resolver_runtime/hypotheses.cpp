#include "skeet/resolver_runtime/hypotheses.hpp"
#include "skeet/resolver_runtime/build_validation.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace skeet::resolver_runtime {
namespace {
float wrap(float angle) noexcept { return std::remainder(angle, 360.0f); }
}
std::array<Hypothesis, 3> solve_hypotheses(const HypothesisInput& in) noexcept {
    std::array<Hypothesis, 3> output{};
    if (!valid_hypothesis_input(in)) {
        for (auto& item : output) item.yaw = std::numeric_limits<float>::quiet_NaN();
        return output;
    }
    const float running = std::clamp(in.running_fraction, 0.0f, 1.0f);
    const float ducking = std::clamp(in.ducking_fraction, 0.0f, 1.0f);
    const float duck = std::clamp(in.duck_amount, 0.0f, 1.0f);
    const float speed = std::clamp(in.speed_fraction, 0.0f, 1.0f);
    float modifier = 1.0f + (-0.2f - 0.3f * speed) * running;
    modifier += duck * ducking * (0.5f - modifier);
    const float low = std::clamp(in.minimum_yaw * modifier, -180.0f, 0.0f);
    const float high = std::clamp(in.maximum_yaw * modifier, 0.0f, 180.0f);
    // Explicit right/neutral/left constraints. Do not manufacture extra
    // animation ticks or seed a two-iteration simulation with +/-118 degrees.
    const float offsets[]{-low, 0.0f, -high};
    for (unsigned index = 0; index < 3; ++index) {
        const float feet = wrap(wrap(in.eye_yaw) + offsets[index]);
        const float delta = wrap(wrap(in.eye_yaw) - feet);
        const float limit = delta >= 0 ? std::fabs(in.maximum_yaw) : std::fabs(in.minimum_yaw);
        const float pose = limit > 1e-6f ? std::clamp(delta / limit * 58.0f, -60.0f, 60.0f) : 0;
        float movement = wrap(wrap(in.movement_yaw) + wrap(wrap(in.feet_yaw) - feet));
        if (std::hypot(in.velocity_x, in.velocity_y) > 0.1f) {
            constexpr double degrees = 180.0 / 3.14159265358979323846;
            const float direction = float(std::atan2(-double(in.velocity_y), -double(in.velocity_x)) * degrees);
            movement = wrap(direction - feet);
        }
        output[index] = {feet, pose, (pose + 60.0f) / 120.0f, (movement + 180.0f) / 360.0f};
    }
    return output;
}
std::array<Hypothesis,maximum_candidates> solve_expanded_hypotheses(const HypothesisInput& input) noexcept {
    const auto extremes=solve_hypotheses(input);
    std::array<Hypothesis,maximum_candidates> output{};
    for (unsigned i=0;i<3;++i) output[i]=extremes[i];
    // Stable IDs: positive/neutral/negative extrema, then paired low/mid delta.
    // Fractions follow the captured speed/duck yaw bounds, not a fixed 58 degrees.
    for (unsigned level=0;level<2;++level) for (unsigned side=0;side<2;++side) {
        const auto& edge=extremes[side == 0 ? 0 : 2];
        const auto& center=extremes[1];
        const float fraction=level == 0 ? .35f : .6f;
        const float feet=wrap(center.yaw+wrap(edge.yaw-center.yaw)*fraction);
        const float pose=edge.pose_yaw*fraction;
        const float move=wrap(center.move_pose_parameter*360.f-180.f-wrap(feet-center.yaw));
        output[3+level*2+side]={feet,pose,(pose+60.f)/120.f,(move+180.f)/360.f};
    }
    if (input.has_movement_hint && valid_hypothesis_input(input) && std::fabs(input.movement_pose_hint)>1.f) {
        const float positive=std::fabs(wrap(input.eye_yaw-output[2].yaw));
        const float negative=std::fabs(wrap(input.eye_yaw-output[0].yaw));
        const float delta=std::clamp(input.movement_pose_hint,-negative,positive);
        unsigned selected=delta<0 ? 3 : 4;
        for (unsigned i:{selected,selected+2})
            if (std::fabs(wrap(input.eye_yaw-output[i].yaw)-delta)<
                std::fabs(wrap(input.eye_yaw-output[selected].yaw)-delta)) selected=i;
        const float feet=wrap(input.eye_yaw-delta);
        const float limit=delta>=0 ? std::fabs(input.maximum_yaw) : std::fabs(input.minimum_yaw);
        const float pose=limit>1e-6f ? std::clamp(delta/limit*58.f,-60.f,60.f) : 0.f;
        const float move=wrap(extremes[1].move_pose_parameter*360.f-180.f-wrap(feet-extremes[1].yaw));
        output[selected]={feet,pose,(pose+60.f)/120.f,(move+180.f)/360.f};
    }
    return output;
}
} // namespace skeet::resolver_runtime
