#include "Test.hpp"
#include "Core/Jobs.hpp"
#include <array>
#include <atomic>
#include <barrier>
#include <numeric>
#include <thread>

using namespace ge::jobs;
TEST(jobs, invalid_graph_inputs) {
    Graph graph;
    test::throws<std::invalid_argument>([&]{ graph.add("future",[](auto){},{0}); });
    test::throws<std::invalid_argument>([&]{ graph.add("empty",{}); });
    test::throws<std::invalid_argument>([&]{ graph.add("range",[](auto){},{},{{1,Access::write,4,4}}); });
    test::throws<std::invalid_argument>([]{ Executor pool(0); });
    CHECK(graph.size()==0);
    Executor pool(1);
    CHECK(pool.run(graph).completed==0);
}
TEST(jobs, serial_parallel_equivalence) {
    constexpr std::size_t n=256;
    Graph graph;
    std::array<int,n> values{};
    std::array<std::atomic<int>,n> calls{};
    int total{};
    for (std::size_t i=0; i<n; ++i) {
        graph.add("produce",[&,i](auto){
            if ((i%7)==0) std::this_thread::yield();
            values[i]=static_cast<int>(i*i);
            ++calls[i];
        },{},{{17,Access::write,i,i+1}});
    }
    auto reduce = graph.add("reduce",[&](auto){
        total = std::accumulate(values.begin(),values.end(),0);
    },{},{{17,Access::read}});
    graph.add("clear",[&](auto){ values.fill(-1); },{reduce,reduce},{{17,Access::write}});
    CHECK(graph.serial().completed == n+2);
    const int reference = total;
    CHECK(reference == 5559680);
    for (auto workers : {1u,2u,6u}) {
        Executor pool(workers);
        for (int k=0; k<16; ++k) {
            for (auto& count : calls) count.store(0);
            total = -1;
            auto report = pool.run(graph);
            CHECK(report.completed == n+2 && !report.cancelled);
            CHECK(total==reference && report.milliseconds.size()==n+2);
            for (std::size_t i=0; i<n; ++i) CHECK(calls[i].load()==1 && values[i]==-1);
        }
    }
}
TEST(jobs, disjoint_writes_overlap_in_time) {
    Graph g;
    std::barrier sync(2);
    std::array<int,2> outputs{};
    for (std::size_t i=0;i<2;++i) {
        g.add("worker",[&,i](auto) {
            sync.arrive_and_wait();
            outputs[i]=1;
        },{},{{1,Access::write,i,i+1}});
    }
    Executor pool(2);
    CHECK(pool.run(g).completed==2);
    CHECK(outputs[0]+outputs[1]==2);
}
TEST(jobs, inferred_read_write_order) {
    int value=1;
    Graph g;
    g.add("read",[&](auto){ CHECK(value==1); },{},{{1,Access::read}});
    g.add("change",[&](auto){ value=2; },{},{{1,Access::write}});
    g.add("change again",[&](auto){ CHECK(value==2); value=3; },{},{{1,Access::write}});
    g.add("consume",[&](auto){ CHECK(value==3); },{},{{1,Access::read}});
    Executor pool(4);
    for (int i=0;i<100;++i) {
        value=1;
        CHECK(pool.run(g).completed==4);
    }
}
TEST(jobs, cancellation_and_reuse) {
    Executor pool(4);
    std::stop_source stop;
    Graph graph;
    bool ran = false;
    auto first = graph.add("cancel",[&](auto){ stop.request_stop(); });
    graph.add("blocked",[&](auto){ ran=true; },{first});
    auto report = pool.run(graph,stop.get_token());
    CHECK(report.completed==1 && report.cancelled && !ran);
    CHECK(pool.run(graph,stop.get_token()).completed==0);
    CHECK(graph.serial(stop.get_token()).completed==0);
    CHECK(pool.run(graph).completed==2 && ran);
}
TEST(jobs, worker_exception_and_shutdown) {
    for (int i=0;i<12;++i) {
        Executor pool(3);
        Graph graph;
        auto fail=graph.add("throws",[](auto){ throw std::runtime_error("task failure"); });
        bool ran=false;
        graph.add("blocked",[&](auto){ran=true;},{fail});
        test::throws<std::runtime_error>([&]{ (void)pool.run(graph); });
        CHECK(!ran);
        Graph ok;
        ok.add("recover",[&](auto){ran=true;});
        CHECK(pool.run(ok).completed==1 && ran);
    }
}
TEST(jobs, recursive_run_rejected) {
    Executor pool(2);
    Graph parent, child;
    parent.add("attempt nested run",[&](auto){
        test::throws<std::logic_error>([&]{ (void)pool.run(child); });
    });
    CHECK(pool.run(parent).completed==1);
}
