#pragma once
#include "Core/Math.hpp"
#include <array>
#include <cmath>
#include <stdexcept>

namespace ge::physics {
// Relative joint coordinates, SI. A material point can belong to more
// than one joint (e.g. either end of a deforming span). For a virtual
// displacement dq of one coordinate, dX=jacobian*dq. For a force F,
// dW=F.dX; the global force/moment integrals stay untouched.
template<size_t N>
struct LinkResistance {
    using V=math::Vec3;
    using Row=std::array<double,N>;
    Row pressure{},shear{};
    void contribute(size_t i,V jacobian,V normalForce,V frictionForce){
        const double p=math::dot(normalForce,jacobian),s=math::dot(frictionForce,jacobian);
        if(i>=N||!std::isfinite(p+s))throw std::invalid_argument("joint load");
        pressure[i]+=p;shear[i]+=s;
    }
    Row total()const{
        Row result{};
        for(size_t i=0;i<N;++i)result[i]=pressure[i]+shear[i];
        return result;
    }
    static double work(const Row& load,const Row& rate){
        double w=0.;
        for(size_t i=0;i<N;++i)w+=load[i]*rate[i];
        if(!std::isfinite(w))throw std::invalid_argument("joint power");
        return w;
    }
    // Filter generalized forces with the same time constant and scale
    // as their parent wrench, including at velocities equal to zero.
    void filter(Row& applied,double gain,double alpha)const{
        if(!(gain>=0.&&gain<=1.&&alpha>=0.&&alpha<=1.))throw std::invalid_argument("joint filter");
        for(size_t i=0;i<N;++i)
            applied[i]=applied[i]*(1.-alpha)+(pressure[i]+shear[i])*gain*alpha;
    }
};
}
