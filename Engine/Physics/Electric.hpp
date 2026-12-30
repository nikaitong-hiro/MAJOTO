#pragma once
#include <array>
#include <span>
namespace ge::physics::electric {
// Generic rectified generator model. Voltage in V, resistance in ohm, current in A.
struct Generator { double volts{},resistance{.12},limit{28.}; };
struct Supply {
    double voltage{},current{},loadW{},lineLossW{};
    int online{};
    std::array<double,4> amps{};
};
Supply solve(std::span<const Generator> sources,double conductance);
}
