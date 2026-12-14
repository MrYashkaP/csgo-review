#include "skeet/rage/spread_miss_log.hpp"
#include "skeet/rage/settings.hpp"
#include "skeet/misc/logs.hpp"

namespace skeet::rage {
void log_spread_miss(const ShotLogSettings& settings, misc::NormalLog& output) {
    if (!settings.spread_misses.value)
        return;
    output.format("%s", "Missed shot: ray missed stored hitboxes (spread, obstruction, or record mismatch)");
}
}
