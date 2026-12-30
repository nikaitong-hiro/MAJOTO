#include "Test.hpp"
#include "Core/Memory.hpp"
#include <atomic>
#include <limits>
#include <thread>
using namespace ge::memory;

TEST(memory, aligned_blocks) {
    TrackedHeap heap("test");
    for (std::size_t a=1; a<=4096; a*=2) {
        void* p = heap.allocate(257,a);
        CHECK(reinterpret_cast<std::uintptr_t>(p)%a==0);
        CHECK(heap.stats().live_bytes==257 && heap.stats().live_blocks==1);
        auto leaks = heap.outstanding();
        CHECK(leaks.size()==1 && leaks[0].bytes==257 && leaks[0].site.line()>0);
        heap.release(p);
        CHECK(heap.stats().live_bytes==0 && heap.outstanding().empty());
    }
    CHECK(heap.stats().peak_bytes==257);
}
TEST(memory, allocation_recovery) {
    TrackedHeap heap("failure-injection");
    test::throws<std::invalid_argument>([&]{ (void)heap.allocate(1,3); });
    test::throws<std::bad_alloc>([&]{ (void)heap.allocate(std::numeric_limits<std::size_t>::max()); });
    CHECK(heap.stats().failures==1 && heap.stats().live_bytes==0);
    int unrelated{};
    test::throws<std::invalid_argument>([&]{ heap.release(&unrelated); });
    heap.release(heap.allocate(64));
}
TEST(memory, front_and_back_guard) {
    TrackedHeap heap("intentional guard probe");
    // These bytes belong to the tracker's padded backing allocation.
    for (int offset : {-1,16}) {
        auto* p = static_cast<std::byte*>(heap.allocate(16));
        p[offset] = std::byte{};
        test::throws<std::runtime_error>([&]{ heap.release(p); });
    }
    CHECK(heap.stats().guard_errors==2 && heap.stats().live_blocks==0);
}
TEST(memory, scratch_reuse) {
    alignas(128) std::array<std::byte,256> storage{};
    Arena arena(storage);
    void* first = arena.allocate(1,1);
    CHECK(arena.allocate(128,128)==storage.data()+128);
    CHECK(arena.used()==256);
    test::throws<std::bad_alloc>([&]{ (void)arena.allocate(1); });
    arena.reset();
    CHECK(arena.used()==0 && arena.peak()==256);
    CHECK(arena.allocate(64,64)==first);
}
TEST(memory, recycled_slot) {
    Pool<std::string,2> pool;
    auto old = pool.create("bridge");
    auto other = pool.create("rock");
    test::throws<std::bad_alloc>([&]{ (void)pool.create("overflow"); });
    CHECK(pool.destroy(old));
    auto fresh = pool.create("river");
    CHECK(old.index==fresh.index && old.generation!=fresh.generation);
    CHECK(!pool.get(old) && !pool.destroy(old));
    CHECK(*pool.get(fresh)=="river" && *pool.get(other)=="rock");
    CHECK(pool.size()==2);
}
TEST(memory, threaded_balance) {
    TrackedHeap heap("workers");
    {
        std::array<std::jthread,6> threads;
        for (auto& t : threads) t = std::jthread([&]{
            for (int i=0; i<2000; ++i) heap.release(heap.allocate(32,32));
        });
    }
    CHECK(heap.stats().peak_bytes>=32 && heap.stats().live_bytes==0);
    CHECK(heap.stats().guard_errors==0 && heap.stats().live_blocks==0);
}
