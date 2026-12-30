#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <new>
#include <optional>
#include <source_location>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ge::memory {
struct Statistics {
    std::size_t live_bytes{}, peak_bytes{}, live_blocks{}, failures{}, guard_errors{};
};
struct Allocation {
    std::size_t bytes;
    std::source_location site;
};

// One tracker per subsystem. Caller owns allocated objects and their destruction.
class TrackedHeap {
    struct Block {
        std::byte* base;
        Allocation info;
    };
    std::string name_;
    mutable std::mutex mutex_;
    std::unordered_map<void*, Block> blocks_;
    Statistics stats_;
public:
    explicit TrackedHeap(std::string name) : name_(std::move(name)) {}
    ~TrackedHeap();
    TrackedHeap(const TrackedHeap&) = delete;
    TrackedHeap& operator=(const TrackedHeap&) = delete;
    [[nodiscard]] void* allocate(std::size_t bytes, std::size_t alignment = alignof(std::max_align_t),
        std::source_location site = std::source_location::current());
    void release(void* ptr); // Corruption is reported after the bad block has been freed.
    [[nodiscard]] Statistics stats() const;
    [[nodiscard]] std::vector<Allocation> outstanding() const;
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
};

// Non-owning, single-threaded scratch region. No object destructors are run on reset.
class Arena {
    std::span<std::byte> buffer_;
    std::size_t used_{}, peak_{};
public:
    explicit Arena(std::span<std::byte> bytes) : buffer_(bytes) {}
    Arena(const Arena&) = delete;
    Arena& operator=(const Arena&) = delete;
    [[nodiscard]] void* allocate(std::size_t bytes, std::size_t alignment = alignof(std::max_align_t));
    [[nodiscard]] std::size_t used() const noexcept { return used_; }
    [[nodiscard]] std::size_t peak() const noexcept { return peak_; }
    void reset() noexcept { used_ = 0; }
};

// Indices never move; generation checks reject handles to recycled objects.
template<class T, std::size_t N>
class Pool {
    static_assert(N > 0);
public:
    struct Handle { std::size_t index; std::uint64_t generation; };
    Pool() { for (std::size_t i=0; i<N; ++i) free_[i] = N-1-i; }
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;
    template<class... Args> [[nodiscard]] Handle create(Args&&... args) {
        if (!available_) throw std::bad_alloc();
        const auto index = free_[available_-1];
        slots_[index].emplace(std::forward<Args>(args)...);
        --available_;
        return {index, generations_[index]};
    }
    [[nodiscard]] T* get(Handle h) noexcept {
        if (h.index >= N || generations_[h.index]!=h.generation || !slots_[h.index]) return nullptr;
        return &*slots_[h.index];
    }
    bool destroy(Handle h) {
        if (!get(h)) return false;
        slots_[h.index].reset();
        ++generations_[h.index];
        free_[available_++] = h.index;
        return true;
    }
    [[nodiscard]] std::size_t size() const noexcept { return N-available_; }
private:
    std::array<std::optional<T>, N> slots_{};
    std::array<std::uint64_t, N> generations_{};
    std::array<std::size_t, N> free_{};
    std::size_t available_ = N;
};
} // namespace ge::memory
