#pragma once
#include <array>
#include <cmath>
namespace skeet::resolver_v2 {
struct ImpactRay {
    std::array<float,3> origin{},direction{};
    bool valid=false;
};
// Impact coordinates are not an observation of the muzzle location. Preserve
// the captured source verbatim; never project it onto a fitted impact line.
inline ImpactRay impact_ray(const std::array<float,3>& source,
                            const std::array<float,3>& impact) noexcept {
    ImpactRay result;result.origin=source;
    std::array<double,3> delta{};
    for (unsigned i=0;i<3;++i) {
        if (!std::isfinite(source[i]) || !std::isfinite(impact[i])) return result;
        delta[i]=double(impact[i])-source[i];
    }
    const double length=std::hypot(std::hypot(delta[0],delta[1]),delta[2]);
    if (!(length>1e-6) || !std::isfinite(length)) return result;
    for (unsigned i=0;i<3;++i) result.direction[i]=float(delta[i]/length);
    result.valid=true;
    return result;
}
}
