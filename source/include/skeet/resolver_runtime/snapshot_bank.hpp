#pragma once
#include "skeet/resolver_runtime/hypotheses.hpp"
#include <array>
#include <mutex>
#include <optional>

namespace skeet::resolver_runtime {
// Animation limits/blends belong to the received snapshot, not the entity's
// current state when an older record is reconstructed or extrapolated.
class HypothesisSnapshotBank {
    struct Entry { bool valid = false; std::int32_t receive_tick = 0; HypothesisInput input{}; };
    std::array<Entry, 32> entries_{};
    std::size_t next_ = 0;
    mutable std::mutex mutex_;
public:
    std::optional<HypothesisInput> find(std::int32_t receive_tick) const {
        std::lock_guard lock(mutex_);
        for (const auto& entry : entries_)
            if (entry.valid && entry.receive_tick == receive_tick && entry.input.interval>0) return entry.input;
        return std::nullopt;
    }
    void remember(std::int32_t receive_tick, const HypothesisInput& input, bool finalize = false) {
        std::lock_guard lock(mutex_);
        for (auto& entry : entries_)
            if (entry.valid && entry.receive_tick == receive_tick) {
                if (finalize || entry.input.interval<=0) {
                    auto replay=entry.input.replay;entry.input=input;
                    if (!entry.input.replay) entry.input.replay=std::move(replay);
                }
                return;
            }
        entries_[next_] = {true, receive_tick, input};
        next_ = (next_ + 1) % entries_.size();
    }
    std::shared_ptr<const AnimationReplaySnapshot> replay_seed(std::int32_t tick) const {
        std::lock_guard lock(mutex_);
        for (const auto& entry:entries_) if (entry.valid && entry.receive_tick==tick) return entry.input.replay;
        return {};
    }
    void remember_replay(std::int32_t tick,std::shared_ptr<const AnimationReplaySnapshot> replay) {
        std::lock_guard lock(mutex_);
        for (auto& entry:entries_) if (entry.valid && entry.receive_tick==tick) {entry.input.replay=std::move(replay);return;}
        HypothesisInput input{};input.replay=std::move(replay);
        entries_[next_]={true,tick,std::move(input)};next_=(next_+1)%entries_.size();
    }
    void reset() {
        std::lock_guard lock(mutex_);
        entries_ = {};
        next_ = 0;
    }
};
}
