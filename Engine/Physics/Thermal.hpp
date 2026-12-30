#pragma once

namespace ge::physics::thermal {
// A single lumped thermal mass coupled to an ambient bath. All values are SI.
struct Body { double kelvin, joulesPerK; };
struct Flux { double watts, ambientK, wattsPerK; };
struct Transfer { double storedJ, rejectedJ; };
double equilibrium(Flux flux);
// Integrate a constant input exactly. No mutation if validation fails.
Transfer advance(Body& body, Flux flux, double seconds);

// Two independent thermal masses. Dissipated real power is supplied by
// the electrical model. Never apply cable I^2 R losses to the device twice.
struct CircuitState {
    double lineK{},deviceK{};
    [[nodiscard]] bool initialized()const{return lineK>0.;}
    [[nodiscard]] bool valid()const;
};
struct CircuitBoundary {
    double lineW,deviceW,airK,airSpeed;
    double compartmentK=293.15;
    [[nodiscard]] double lineCooling()const{return 1.6+.008*airSpeed;}
};
struct CircuitTransfer { Transfer line,device; };
CircuitTransfer advance(CircuitState& state,CircuitBoundary boundary,double seconds);
}
