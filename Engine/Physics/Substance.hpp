#pragma once
#include "BodyLoads.hpp"
#include <cstdint>
#include <string_view>
#include <utility>

namespace ge::physics::matter {
struct Material {
    std::string_view id,source,units;
    unsigned revision;
    double minK,maxK,meltK,density,cpSolid,cpLiquid,latent;
};
const Material& lookup(std::string_view id,unsigned revision);
struct Phase {
    double kelvin,iceKg,liquidKg;
};
// Reference enthalpy is zero for solid at the melting point. Store one
// extensive quantity, never two separately rounded solid/liquid counters.
struct Water {
    std::int64_t mg{};
    double enthalpyJ{};
    double kg()const{return double(mg)*1.e-6;}
    static Water at(std::int64_t mg,double kelvin,double liquidAtMelt=1.);
    Phase state()const;
    void admit(Water parcel);
    Water withdraw(std::int64_t amount);
    void heat(double joules);
    mechanics::BodyMass cylinder(double dryKg,double radius,double height)const;
};
struct Conversion {
    double originalKg,convertedKg,chemicalJ,sensibleJ;
};
// Optional fictional colour indicator, thermally isolated from potable water.
Conversion convert(Conversion previous,double elapsed);
}
