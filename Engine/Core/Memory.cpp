#include "Memory.hpp"
#include <algorithm>
#include <bit>
#include <cstdio>
#include <limits>
#include <memory>
#include <new>

namespace ge::memory {
namespace {
constexpr std::size_t padding = 16;
constexpr std::byte marker{0xAB};
void validate_request(std::size_t n, std::size_t align) {
    if (n == 0 || !std::has_single_bit(align)) throw std::invalid_argument("Invalid size or alignment");
}
}
TrackedHeap::~TrackedHeap() {
    for (const auto& [address, block] : blocks_) {
        const auto& a = block.info;
        std::fprintf(stderr, "Unreleased allocation [%s] %zu bytes at %s:%u\n", name_.c_str(),
                     a.bytes, a.site.file_name(), static_cast<unsigned>(a.site.line()));
        delete[] block.base;
    }
}
void* TrackedHeap::allocate(std::size_t bytes, std::size_t alignment, std::source_location site) {
    validate_request(bytes, alignment);
    std::lock_guard lock(mutex_);
    try {
        constexpr auto limit = std::numeric_limits<std::size_t>::max();
        if (bytes > limit - 2*padding - (alignment-1)) throw std::bad_alloc();
        std::size_t space = bytes + alignment - 1;
        auto storage = std::make_unique_for_overwrite<std::byte[]>(space + 2*padding);
        void* cursor = storage.get() + padding;
        auto* p = static_cast<std::byte*>(std::align(alignment, bytes, cursor, space));
        if (!p) throw std::bad_alloc();
        std::fill_n(p-padding, padding, marker);
        std::fill_n(p+bytes, padding, marker);
        blocks_.emplace(p, Block{storage.get(), {bytes,site}});
        storage.release();
        stats_.live_bytes += bytes;
        ++stats_.live_blocks;
        stats_.peak_bytes = std::max(stats_.peak_bytes, stats_.live_bytes);
        return p;
    } catch (const std::bad_alloc&) {
        ++stats_.failures;
        std::fprintf(stderr, "Allocation failed [%s] %zu bytes at %s:%u\n", name_.c_str(),
                     bytes, site.file_name(), static_cast<unsigned>(site.line()));
        throw;
    }
}
void TrackedHeap::release(void* ptr) {
    if (!ptr) return;
    std::lock_guard lock(mutex_);
    auto it = blocks_.find(ptr);
    if (it == blocks_.end()) throw std::invalid_argument("Unknown or released allocation");
    auto block = it->second;
    const auto bytes = block.info.bytes;
    const auto* p = static_cast<const std::byte*>(ptr);
    bool damaged = false;
    for (std::size_t i=0; i<padding; ++i) {
        if ((p-padding)[i] != marker || p[bytes+i] != marker) damaged = true;
    }
    blocks_.erase(it);
    delete[] block.base;
    stats_.live_bytes -= bytes;
    --stats_.live_blocks;
    if (damaged) {
        ++stats_.guard_errors;
        throw std::runtime_error(name_ + " guard damaged at allocation " + block.info.site.file_name()
                                 + ":" + std::to_string(block.info.site.line()));
    }
}
Statistics TrackedHeap::stats() const {
    std::lock_guard lock(mutex_);
    return stats_;
}
std::vector<Allocation> TrackedHeap::outstanding() const {
    std::lock_guard lock(mutex_);
    std::vector<Allocation> result;
    result.reserve(blocks_.size());
    for (const auto& item : blocks_) result.push_back(item.second.info);
    return result;
}
void* Arena::allocate(std::size_t bytes, std::size_t alignment) {
    validate_request(bytes, alignment);
    if (bytes > buffer_.size() - used_) throw std::bad_alloc();
    void* cursor = buffer_.data()+used_;
    std::size_t left = buffer_.size()-used_;
    if (!std::align(alignment,bytes,cursor,left)) throw std::bad_alloc();
    used_ = buffer_.size() - left + bytes;
    peak_ = std::max(peak_,used_);
    return cursor;
}
} // namespace ge::memory
