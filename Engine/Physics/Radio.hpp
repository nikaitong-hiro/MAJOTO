#pragma once
namespace ge::physics::radio {
struct Carrier {
    double hz{},wavelengthM{},drive{};
};
struct Echo {
    double delayS{},inPhase{},quadrature{};
    double magnitude() const;
};
Carrier tune(double hz,double normalizedDrive);
// Complex envelope of a single return. The caller supplies the scene's amplitude model.
Echo propagate(Carrier source,double distanceM,double amplitude);
}
