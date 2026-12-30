#pragma once
#include <array>
namespace ge::physics::ac {
// Single-phase or balanced three-phase Y circuit. RMS phase voltage and series RLC per phase.
// Zero capacitance denotes a bypassed capacitor. Wire loss is external to the load.
struct Circuit {
    double sourceV{},hz{},ohm{},henry{},farad{},wireOhm{};
    int phases=1;
};
struct Reading {
    double hz{},phaseV{},lineV{},amps{},realW{},reactiveVar{},apparentVA{},lineLossW{},powerFactor{},lagRad{};
    std::array<double,3> phaseAngles{};
};
Reading solve(Circuit circuit);
}
