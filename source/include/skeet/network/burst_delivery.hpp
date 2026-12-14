#pragma once
#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
namespace skeet::network {
struct BurstPair {
    std::uint32_t first=0,second=0;
    bool valid=false,range_declared=false,range_encoded=false,local_send_accepted=false;
    bool first_fire=false,second_fire=false,first_hurt=false,second_hurt=false;
};
class BurstDeliveryLedger {
    std::array<BurstPair,64> pairs_{};
    unsigned next_=0;
    mutable std::mutex mutex_;
    static bool contains(std::uint32_t command,std::uint32_t first,std::uint32_t last) noexcept {
        const auto span=last-first;
        return span<150 && command-first<=span;
    }
public:
    bool record(std::uint32_t first,std::uint32_t second) noexcept {
        if (second-first==0 || second-first>=150) return false;
        std::lock_guard lock(mutex_);
        for (const auto& p:pairs_) if(p.valid&&p.first==first&&p.second==second)return false;
        pairs_[next_++%pairs_.size()]={first,second,true};return true;
    }
    void packet(std::uint32_t first,std::uint32_t last,bool encoded,bool accepted) noexcept {
        if (last-first>=150) return;
        std::lock_guard lock(mutex_);
        for (auto& p:pairs_) if(p.valid&&contains(p.first,first,last)&&contains(p.second,first,last)) {
            p.range_declared=true;
            p.range_encoded=p.range_encoded||encoded;
            p.local_send_accepted=p.local_send_accepted||(encoded&&accepted);
        }
    }
    std::optional<BurstPair> feedback(std::uint32_t command,bool hurt) noexcept {
        std::lock_guard lock(mutex_);
        for(auto& p:pairs_) if(p.valid&&(p.first==command||p.second==command)) {
            bool& flag=hurt ? (p.first==command?p.first_hurt:p.second_hurt)
                            : (p.first==command?p.first_fire:p.second_fire);
            if(flag)return std::nullopt;
            flag=true;return p;
        }
        return std::nullopt;
    }
    std::optional<BurstPair> find(std::uint32_t first) const noexcept {
        std::lock_guard lock(mutex_);
        for(const auto& p:pairs_)if(p.valid&&p.first==first)return p;
        return std::nullopt;
    }
    void reset() noexcept {std::lock_guard lock(mutex_);pairs_={};next_=0;}
};
inline BurstDeliveryLedger burst_delivery;
}
