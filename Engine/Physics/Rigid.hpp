#pragma once
#include "Scene/World.hpp"
#include <array>
namespace ge::physics {
using math::Vec3;
using scene::Id;
struct Particle {
    Vec3 p{},v{};
    double angle{},spin{};
    unsigned resting{};
    bool asleep() const {return resting>=24;}
};
struct Support {
    scene::Transform deck;
    double limit{};
    Id id{};
};
struct State {
    Particle rock{};
    double radius{},mass{};
    Id rock_id{};
    Support bridge{};
    bool broken{};
    std::array<Particle,12> boards{};
    double peak_impulse{};
};
struct Contact {
    double impulse{},time{};
    Vec3 point{};
    bool fracture=false;
};
struct Profile {
    double step=1./120;
    double gravity=9.81;
};
struct Solver {
    virtual ~Solver()=default;
    virtual std::string_view name() const=0;
    virtual Contact integrate(State& state,Profile params) const=0;
};
class RigidSolver final:public Solver {
public:
    std::string_view name() const override{return "rigid.ballistic.v1";}
    Contact integrate(State& state,Profile params) const override;
};
State initial(const scene::Snapshot& scene);
Vec3 plank_size(const Support& bridge);
}
