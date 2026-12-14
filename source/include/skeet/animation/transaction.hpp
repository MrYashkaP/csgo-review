#pragma once
#include <array>
#include <cstddef>
#include <cstring>
#include <stdexcept>

namespace skeet::animation {
// Fixed-capacity undo log: no allocations while engine state is installed.
class MemoryTransaction {
    struct Entry { void* target; std::array<std::byte, 16> bytes; std::size_t size; };
    std::array<Entry, 32> entries_{};
    std::size_t count_ = 0;
public:
    template<class T> void remember(T* target) {
        static_assert(sizeof(T) <= 16);
        if (!target) return;
        if (count_ == entries_.size()) throw std::logic_error("Bone state undo capacity exceeded");
        auto& entry = entries_[count_++];
        entry.target = target;
        entry.size = sizeof(T);
        std::memcpy(entry.bytes.data(), target, sizeof(T));
    }
    ~MemoryTransaction() {
        while (count_) {
            const auto& entry = entries_[--count_];
            std::memcpy(entry.target, entry.bytes.data(), entry.size);
        }
    }
    MemoryTransaction() = default;
    MemoryTransaction(const MemoryTransaction&) = delete;
    MemoryTransaction& operator=(const MemoryTransaction&) = delete;
};
template<class F> class ScopeRestore {
    F restore_;
public:
    explicit ScopeRestore(F restore) : restore_(restore) {}
    ~ScopeRestore() { restore_(); }
};
} // namespace skeet::animation
