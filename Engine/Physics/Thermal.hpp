#pragma once

namespace ge::physics::thermal {
// A single lumped thermal mass coupled to an ambient bath. All values are SI.
struct Body { double kelvin, joulesPerK; };
struct Flux { double watts, ambientK, wattsPerK; };
struct Transfer { double storedJ, rejectedJ; };
double equilibrium(Flux flux);
// Integrate a constant input exactly. No mutation if validation fails.
Transfer advance(Body& body, Flux flux, double seconds);
}
