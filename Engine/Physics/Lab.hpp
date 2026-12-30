#pragma once
#include "Physics/Mode.hpp"
#include "Physics/Rigid.hpp"
#include <string>
namespace ge::physics {
enum class Fault { none, unsupported, version, memory };
struct Cell {
    double h{},q{};
    bool operator==(const Cell&) const=default;
};
struct ParticleNode {Vec3 position{},velocity{};};
struct Cloth {
    static constexpr unsigned cols=9,rows=7;
    static constexpr double spacing=.16;
    std::array<ParticleNode,cols*rows> points{};
    Cloth();
    void advance(double dt,int iterations);
    double stretch() const;
    double anchor_error() const;
};
struct Pool {
    std::vector<Cell> cells;
    void advance(double dt);
    Pool convert(unsigned size) const;
    Cell totals() const;
};
struct LabState {
    unsigned version=1;
    std::uint64_t tick{};
    Mode mode=Mode::realtime;
    State rigid,control;
    unsigned events{},control_events{};
    double impact_time{};
    ParticleNode drop{{0,10,0},{}};
    ParticleNode pendulum;
    Cloth cloth;
    Pool pool;
};
struct Metrics {
    double max_drop_error{},max_length_error{},max_stretch{},anchor_error{},water_error{},min_depth=10;
    double impulse_error{},time_error{},elapsed_ms{};
    unsigned events{},control_events{};
};
class Lab {
    LabState state_;
    RigidSolver solver_;
    bool paused_=true;
public:
    explicit Lab(const scene::Snapshot& source,Mode initial_mode=Mode::realtime);
    const LabState& state() const{return state_;}
    bool paused() const{return paused_;}
    void pause(bool flag){paused_=flag;}
    void advance();
    bool change(Mode target,Fault fault=Fault::none);
    static unsigned resolution(Mode mode){return mode==Mode::precision?64:32;}
    static unsigned substeps(Mode mode){return mode==Mode::precision?4:1;}
};
Metrics measure(const scene::Snapshot& source,Mode mode);
std::string report(const scene::Snapshot& source);
}
