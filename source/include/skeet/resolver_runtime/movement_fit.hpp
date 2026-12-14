#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>

namespace skeet::resolver_runtime {
struct MovementPoseFit {
    float pose = 0.0f, error = std::numeric_limits<float>::infinity();
    unsigned branch = 0, evaluations = 0;
    bool identified = false;
    float lower=0,upper=0;
    bool usable=false;
};
inline bool movement_observation_usable(const std::array<float,3>& previous,
                                        const std::array<float,3>& current) noexcept {
    for (float v:previous) if (!std::isfinite(v)) return false;
    for (float v:current) if (!std::isfinite(v)) return false;
    const float a=std::hypot(previous[0],previous[1]),b=std::hypot(current[0],current[1]);
    if (b<1.f) return false;
    if (a<1.f) return true;
    // Do not confuse ordinary strafe direction changes with an invalid sample.
    // Near reversal remains unsuitable for a single endpoint displacement fit.
    return (previous[0]*current[0]+previous[1]*current[1])/(a*b)>=-.5f;
}
// Invert the model's displacement curve, without fitting across players or
// learning from shots. Multiple compatible yaw intervals remain unresolved.
template <class Residual>
MovementPoseFit fit_movement_pose(float minimum, float maximum, unsigned branches, float tolerance,
                                  Residual residual) {
    MovementPoseFit best;
    if (!std::isfinite(minimum) || !std::isfinite(maximum) || !(maximum > minimum) ||
        branches < 1 || branches > 4 || !(tolerance > 0.0f))
        return best;
    struct Solution {
        float pose, error;
        unsigned branch;
    };
    std::array<Solution, 12> solutions{};
    unsigned count = 0;
    const auto evaluate = [&](float pose, unsigned branch) {
        ++best.evaluations;
        const float error = residual(pose, branch);
        return std::isfinite(error) && error >= 0.0f ? error
                                                     : std::numeric_limits<float>::infinity();
    };
    constexpr unsigned intervals = 16;
    const float step = (maximum - minimum) / float(intervals);
    for (unsigned branch = 0; branch < branches; ++branch) {
        std::array<float, intervals + 1> errors{};
        for (unsigned i = 0; i <= intervals; ++i)
            errors[i] = evaluate(minimum + float(i) * step, branch);
        unsigned minima = 0;
        for (unsigned i = 0; i <= intervals; ++i) {
            if ((i && errors[i] > errors[i - 1]) || (i < intervals && errors[i] > errors[i + 1]))
                continue;
            // A flat or highly oscillatory curve does not identify one pose.
            if (++minima > 3 || count == solutions.size())
                return best;
            float low = minimum + float(i ? i - 1 : 0) * step;
            float high = minimum + float(std::min(i + 1, intervals)) * step;
            float pose = minimum + float(i) * step, error = errors[i];
            for (unsigned iteration = 0; iteration < 8; ++iteration) {
                const float left = low + (high - low) / 3.0f, right = high - (high - low) / 3.0f;
                const float a = evaluate(left, branch), b = evaluate(right, branch);
                if (a < error) {
                    pose = left;
                    error = a;
                }
                if (b < error) {
                    pose = right;
                    error = b;
                }
                if (a <= b)
                    high = right;
                else
                    low = left;
            }
            solutions[count++] = {pose, error, branch};
            if (error < best.error) {
                best.pose = pose;
                best.error = error;
                best.branch = branch;
            }
        }
    }
    if (!(best.error <= tolerance))
        return best;
    for (unsigned i = 0; i < count; ++i)
        if (solutions[i].error <= best.error + tolerance &&
            (solutions[i].branch != best.branch || std::fabs(solutions[i].pose - best.pose) > 8.0f))
            return best;
    // Measure the compatible interval rather than rejecting every minimum
    // whose +/-8-degree neighbors also fit. A bounded interval can seed a
    // candidate without being advertised as a uniquely identified yaw.
    const auto boundary=[&](float direction) {
        float inside=best.pose;
        for (unsigned step=1;step<=46;++step) {
            const float outside=std::clamp(best.pose+direction*float(step)*8.f,minimum,maximum);
            if (evaluate(outside,best.branch)>best.error+tolerance) {
                float a=inside,b=outside;
                for (unsigned i=0;i<8;++i) {
                    const float middle=(a+b)*.5f;
                    if (evaluate(middle,best.branch)<=best.error+tolerance) a=middle;else b=middle;
                }
                return a;
            }
            inside=outside;
            if (outside==minimum || outside==maximum) break;
        }
        return inside;
    };
    best.lower=boundary(-1);best.upper=boundary(1);
    const float width=best.upper-best.lower;
    best.usable=std::isfinite(width) && width>=0 && width<=(maximum-minimum)*.5f;
    best.identified=best.usable && width<=16.f;
    return best;
}
}
