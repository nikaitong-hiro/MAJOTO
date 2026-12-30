#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace ge::logic {
struct Policy {
    bool remote=true,offline=false,persistent=true,require_player=false;
    bool operator==(const Policy&) const=default;
};
enum class Op:unsigned { fracture,impulse,limit,constant,at_least,present,close_road,alarm };
std::string_view label(Op op);
Op operation(std::string_view name);
bool branch(Op op);
struct Node {
    unsigned id{};
    Op op{};
    unsigned next{},otherwise{},slot{};
    double value{};
    int x{},y{};
    bool operator==(const Node&) const=default;
};
struct Graph {
    Policy policy;
    std::vector<Node> nodes;
    static Graph bridge();
    Node& node(unsigned id);
    void erase(unsigned id);
    void connect(unsigned source,bool negative,unsigned target);
    bool operator==(const Graph&) const=default;
};
using Variables=std::array<double,4>;
struct Event {double impulse{},limit{};bool present{};};
struct Execution {
    Variables variables{};
    std::vector<unsigned> trace;
    bool close{},alarm{};
};
class Program {
    struct Instruction {Node node;unsigned yes,no;};
    std::vector<Instruction> code_;
    unsigned start_{};
public:
    explicit Program(const Graph&);
    Execution run(Event event,Variables initial={}) const;
};
}
