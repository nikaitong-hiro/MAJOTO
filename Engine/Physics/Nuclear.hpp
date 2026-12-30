#pragma once
#include "Physics/Mode.hpp"

namespace ge::physics::nuclear {
// Synthetic A -> B -> C*. Units are simulated seconds and game energy units.
inline constexpr double parent_half = 8., daughter_half = 4., initial = 4096.;
struct Inventory {
    double parent=initial,daughter{},stable{};
    bool operator==(const Inventory&) const=default;
};
struct Energy {
    double delayed{},heat{},generated{},rejected{},supplied{};
    bool operator==(const Energy&) const=default;
};
struct Settings {
    bool shield=false,online=true,cooling=true;
    double distance=4.;
    bool operator==(const Settings&) const=default;
};
struct Output {
    double activity{},signal{},power{},afterheat{};
    bool operator==(const Output&) const=default;
};
Inventory evolve(Inventory,double seconds,double half_a=parent_half,double half_b=daughter_half);
void advance(Energy&,Settings,double seconds,Mode);
Output measure(Inventory,Energy,Settings,Mode);
double balance(Energy);
}
