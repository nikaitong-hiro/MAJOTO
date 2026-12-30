#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ge::num {
// SI exponents (metres, kg, seconds, kelvin). Ports carry values in their
// declared units; conversion to coherent SI is explicit at each edge.
struct Unit {
    int m{},kg{},s{},K{};
    double scale=1.;
    bool same(Unit b) const{return m==b.m && kg==b.kg && s==b.s && K==b.K;}
    bool operator==(const Unit&) const=default;
};
inline constexpr Unit scalar{},metre{1},second{0,0,1},mass{0,1},kelvin{0,0,0,1},
    flow{0,1,-1},newton{1,1,-2},watt{2,1,-3},joule{2,1,-2},volume{3};
struct Value {double x{}; Unit unit;};
struct Matrix {
    unsigned rows{},cols{};
    std::vector<double> data;
    bool valid() const;
};
struct Result {
    Matrix value;
    double error{};
    std::string failure;
    explicit operator bool()const{return failure.empty();}
};
Result multiply(const Matrix& a,const Matrix& b);
Result solve(const Matrix& a,const Matrix& b,double tolerance=1e-10);
using Rate=std::function<double(double time,double state,double drive)>;
Result integrate(const Rate&,double t,double dt,double y,double drive,double tolerance,unsigned limit);
struct Span {
    uint64_t tick{},first{},total{},run{},longest{};
    double peak{};
    bool operator==(const Span&)const=default;
    bool valid() const;
    bool sample(uint64_t step,double value,double threshold,bool inclusive);
};
enum class Op { input,add,subtract,product,integral,derivative,mean,variance,curve,duration,ode,linear,matmul,component };
using Port=std::size_t;
struct Node {
    std::string name;
    Op op{};
    Unit unit{};
    std::vector<Port> in{};
    std::vector<std::pair<double,double>> table{}; // SI abscissae and ordinates
    Rate rate{};
    double initial{},tolerance=1.e-9;
    unsigned limit=10;
    unsigned rows{},inner{},cols{},component{};
    bool inclusive=true;
};
struct Cell {
    double x{},last{},mean{},sumSquares{},correction{},error{};
    Span stats;
    Matrix values;
};
struct State {
    uint64_t revision{},tick{};
    double dt{};
    std::vector<Cell> cells;
};
struct Diagnostic {
    std::string node,port,reason;
    explicit operator bool()const{return !reason.empty();}
};
class Graph {
    std::vector<Node> nodes_;
    State state_,scratch_;
    Diagnostic validate()const;
    Diagnostic invalid_;
public:
    // Revision belongs to the author. Change it with any topology, unit or RHS change.
    Graph(uint64_t revision,double dt,std::vector<Node>);
    const auto& nodes()const{return nodes_;}
    const State& state()const{return state_;}
    const auto& check()const{return invalid_;}
    const Cell& read(Port i)const{return state_.cells.at(i);}
    Diagnostic restore(const State&);
    Diagnostic commit(uint64_t tick,std::span<const Value> inputs);
};
struct Sample {double t{},x{};};
struct Comparison {
    std::size_t count{},relativeCount{};
    double maximum{},rms{},peakDelta{},maxRelative{};
    std::optional<double> arrivalDelta;
};
Comparison compare(std::span<const Sample> actual,std::span<const Sample> reference,
    double threshold,double relativeFloor);
struct Balance {double residual{};bool closed{};};
Balance budget(std::span<const Value> changes,std::span<const Value> netInflows,Value tolerance);
}
