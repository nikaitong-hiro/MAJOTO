#pragma once
#include "GasVolume.hpp"
#include "FlowBox.hpp"
#include <stdexcept>

namespace ge::physics {
// Seed the compressible solver with a velocity field that respects the
// same stationary mask. Pressure, density and inflow stay at the reference
// values. No impulse from the preparation stage is applied to the body.
inline GasVolume projectedStart(const GasVolume& f,double& before,double& after){
    const auto& p=f.config();
    if(p.edge!=GasVolume::Edge::ground||f.stats().steps)
        throw std::invalid_argument("projected start needs an unadvanced ground domain");
    const auto [nx,ny,nz]=p.cells;
    ge::physics::FlowBox box(nx,ny,nz,p.dx);
    std::vector<unsigned char> solid;
    for(int z=0;z<nz;z++)for(int y=0;y<ny;y++)for(int x=0;x<nx;x++)
        solid.push_back(f.solid({x,y,z}));
    box.mask(solid);
    box.reset(p.air.v);
    before=box.divergenceRms();
    for(int j=0;j<6;j++){
        after=box.condition(200);
        if(after<1.e-4)break;
    }
    if(!(after<.01&&box.wallLeak()==0.))throw std::runtime_error("initial projection");
    std::vector<GasVolume::Gas> field;
    for(int z=0;z<nz;z++)for(int y=0;y<ny;y++)for(int x=0;x<nx;x++){
        auto a=p.air;
        a.v=box.velocity(box.point(x,y,z));
        field.push_back(a);
    }
    return GasVolume(p,field,solid);
}
}
