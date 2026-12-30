#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <limits>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>

namespace ge::jobs {
using Id = std::size_t;
using Work = std::function<void(std::stop_token)>;

// Half-open interval [first, end). Conflicting accesses are ordered by submission.
struct Access {
    std::uint64_t resource;
    enum Mode { read, write } mode;
    std::size_t first = 0;
    std::size_t end = std::numeric_limits<std::size_t>::max();
};
struct Report {
    std::size_t completed{};
    bool cancelled{};
    std::vector<double> milliseconds;
};

class Graph {
public:
    // Only previously added IDs are accepted, so cycles cannot be introduced.
    Id add(std::string name, Work work, std::initializer_list<Id> after = {},
           std::initializer_list<Access> uses = {});
    [[nodiscard]] std::size_t size() const noexcept { return nodes_.size(); }
    [[nodiscard]] const std::string& name(Id i) const { return nodes_.at(i).name; }
    [[nodiscard]] Report serial(std::stop_token cancel = {}) const;
private:
    friend class Executor;
    struct Node {
        std::string name;
        Work work;
        std::vector<Id> predecessors;
        std::vector<Access> uses;
    };
    std::vector<Node> nodes_;
};

// Persistent workers. One synchronous batch per executor; keep its graph immutable until return.
class Executor {
public:
    explicit Executor(std::size_t threads);
    ~Executor();
    Executor(const Executor&) = delete;
    Executor& operator=(const Executor&) = delete;
    [[nodiscard]] Report run(const Graph& graph, std::stop_token cancel = {});
private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace ge::jobs
