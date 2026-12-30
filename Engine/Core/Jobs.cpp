#include "Jobs.hpp"
#include "Diagnostics.hpp"
#include <algorithm>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace ge::jobs {
Id Graph::add(std::string name, Work work, std::initializer_list<Id> after,
              std::initializer_list<Access> uses) {
    if (!work) throw std::invalid_argument("Task needs a callable");
    Node next{std::move(name),std::move(work),after,uses};
    for (auto prior : after)
        if (prior >= size()) throw std::invalid_argument("Invalid predecessor");
    for (auto a : uses) {
        if (a.first >= a.end) throw std::invalid_argument("Empty access interval");
        for (Id i=0; i<size(); ++i) {
            for (auto b : nodes_[i].uses) {
                if (a.resource == b.resource && a.first < b.end && b.first < a.end
                    && (a.mode == Access::write || b.mode == Access::write)) {
                    next.predecessors.push_back(i);
                    break;
                }
            }
        }
    }
    auto& edges = next.predecessors;
    std::sort(edges.begin(),edges.end());
    edges.erase(std::unique(edges.begin(),edges.end()),edges.end());
    nodes_.push_back(std::move(next));
    return size()-1;
}
Report Graph::serial(std::stop_token token) const {
    Report report;
    report.milliseconds.resize(size());
    for (Id i=0; i<size(); ++i) {
        if (token.stop_requested()) break;
        Stopwatch watch;
        nodes_[i].work(token);
        report.milliseconds[i] = watch.seconds()*1000;
        ++report.completed;
    }
    report.cancelled = token.stop_requested();
    return report;
}

struct Executor::State {
    static constexpr auto none = std::numeric_limits<Id>::max();
    struct Batch {
        const Graph& graph;
        std::stop_token cancel;
        std::vector<std::vector<Id>> successors;
        std::vector<std::size_t> pending;
        // An intrusive ready list per worker avoids allocation in the dispatch loop.
        std::vector<Id> head, next;
        std::size_t ready{}, running{};
        std::exception_ptr failure;
        Report result;
        Batch(const Graph& g, std::stop_token token, std::size_t count)
            : graph(g), cancel(token), successors(g.size()), pending(g.size()),
              head(count, none), next(g.size(), none) {
            result.milliseconds.resize(g.size());
            for (Id i=0; i<g.size(); ++i) {
                const auto& deps = g.nodes_[i].predecessors;
                for (auto prior : deps) successors[prior].push_back(i);
                pending[i] = deps.size();
                if (deps.empty()) push(i, i % count);
            }
        }
        void push(Id task, Id worker) {
            next[task] = head[worker];
            head[worker] = task;
            ++ready;
        }
        Id take(Id worker) {
            while (head[worker] == none) worker = (worker+1) % head.size();
            const Id id = head[worker];
            head[worker] = next[id];
            --ready;
            ++running;
            return id;
        }
        bool stopped() const { return failure || cancel.stop_requested(); }
        bool complete() const { return !running && (stopped() || result.completed == graph.size()); }
    };
    std::mutex mutex;
    std::condition_variable available, done;
    Batch* active = nullptr;
    bool exiting = false;
    std::vector<std::thread> workers;
    explicit State(std::size_t count) {
        if (!count) throw std::invalid_argument("Executor needs workers");
        workers.reserve(count);
        try {
            for (Id i=0; i<count; ++i) workers.emplace_back([this,i] { worker(i); });
        } catch (...) {
            shutdown();
            throw;
        }
    }
    void shutdown() {
        {
            std::lock_guard lock(mutex);
            exiting = true;
        }
        available.notify_all();
        for (auto& worker_thread : workers) worker_thread.join();
    }
    ~State() { shutdown(); }

    void worker(Id index) {
        std::unique_lock lock(mutex);
        for (;;) {
            available.wait(lock,[&] { return exiting || (active && active->ready && !active->stopped()); });
            if (exiting) return;
            auto& b = *active;
            const Id id = b.take(index);
            lock.unlock();
            Stopwatch watch;
            std::exception_ptr error;
            try { b.graph.nodes_[id].work(b.cancel); }
            catch (...) { error = std::current_exception(); }
            const auto elapsed = watch.seconds()*1000;
            lock.lock();
            --b.running;
            b.result.milliseconds[id] = elapsed;
            if (error && !b.failure) b.failure = error;
            if (!error) ++b.result.completed;
            if (!b.stopped()) {
                for (Id target : b.successors[id])
                    if (--b.pending[target] == 0) b.push(target, index);
            }
            if (b.complete()) done.notify_one();
            else if (b.ready) available.notify_all();
        }
    }
};
Executor::Executor(std::size_t threads) : state_(std::make_unique<State>(threads)) {}
Executor::~Executor() = default;
Report Executor::run(const Graph& g, std::stop_token cancel) {
    auto& s = *state_;
    State::Batch batch(g,cancel,s.workers.size());
    // The stop callback shares the mutex with wait() so cancellation cannot lose a wakeup.
    std::stop_callback wake(cancel, [&s] {
        std::lock_guard guard(s.mutex);
        s.done.notify_one();
    });
    std::unique_lock lock(s.mutex);
    if (s.active) throw std::logic_error("Executor already running");
    s.active = &batch;
    s.available.notify_all();
    s.done.wait(lock,[&] { return batch.complete(); });
    s.active = nullptr;
    if (batch.failure) std::rethrow_exception(batch.failure);
    batch.result.cancelled = cancel.stop_requested();
    return std::move(batch.result);
}
} // namespace ge::jobs
