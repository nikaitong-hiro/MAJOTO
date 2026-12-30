#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <algorithm>
#include <stdexcept>

namespace ge::physics {
// SI, forward and right in a horizontal chassis frame. Positive yaw turns right.
// The belt state is positive for forward travel (bottom links move aft).
template<std::size_t N> struct TrackContact {
    static_assert(N>0);
    struct Material {
        double longitudinal,lateral,slipScale,sideScale,rolling;
    };
    struct Patch {
        double right,forward,normal;
        Material surface;
    };
    using Patches=std::array<Patch,2*N>;
    struct Spec {double mass,yawInertia,beltInertia;}; // belt inertia reflected to m/s
    struct Motion {
        double forward{},right{},yaw{};
        std::array<double,2> belt{};
    };
    struct Control {
        std::array<double,2> motor{}; // N per side
        double brake{}; // maximum brake force on each belt
    };
    struct Force {double forward{},right{},yaw{};};
    struct Result {
        Force ground{};
        std::array<double,2> travel{},shear{},lateral{},weight{};
        double heat{},rollingLoss{},brakeLoss{},peakUse{};
    };
    // Scale both components to the local friction ellipse. Reactions are
    // dissipative even when a patch moves laterally during a pivot turn.
    static Force reaction(const Patch& p,double longSlip,double sideSlip,double& use){
        const auto& m=p.surface;
        const double u=longSlip/m.slipScale,v=-sideSlip/m.sideScale;
        const double r=std::hypot(u,v);
        const double k=1./std::max(1.,r);
        use=p.normal>0.?std::min(1.,r):0.;
        const double a=p.normal*m.longitudinal*u*k,b=p.normal*m.lateral*v*k;
        return {a,b,p.forward*b-p.right*a};
    }
    static Result advance(const Spec& spec,const Patches& patches,Motion& v,Control command,
                          Force external,double dt){
        if(!(dt>0.&&dt<=.05&&spec.mass>0.&&spec.yawInertia>0.&&spec.beltInertia>0.&&command.brake>=0.)||
           !std::isfinite(spec.mass+spec.yawInertia+spec.beltInertia+command.brake+command.motor[0]+command.motor[1]+
              external.forward+external.right+external.yaw+v.forward+v.right+v.yaw+v.belt[0]+v.belt[1]))
            throw std::invalid_argument("invalid track dynamics");
        Result out;
        std::array<double,2> resistance{};
        const double invM=1./spec.mass,invB=1./spec.beltInertia,invI=1./spec.yawInertia;
        double stiffness=0.;
        for(std::size_t i=0;i<2*N;++i){
            const auto& p=patches[i];
            const auto& m=p.surface;
            if(!(p.normal>=0.&&m.longitudinal>=0.&&m.lateral>=0.&&m.slipScale>0.&&m.sideScale>0.&&m.rolling>=0.)||
                !std::isfinite(p.normal+p.right+p.forward+m.longitudinal+m.lateral+m.slipScale+m.sideScale+m.rolling))
                throw std::invalid_argument("invalid track patch");
            out.weight[i/N]+=p.normal;
            resistance[i/N]+=p.normal*m.rolling;
            stiffness+=p.normal*(m.longitudinal/m.slipScale*(invM+invB+p.right*p.right*invI)
                               +m.lateral/m.sideScale*(invM+p.forward*p.forward*invI));
        }
        // A trace bound on the mass-scaled linearised patch Jacobian limits
        // explicit creep integration. Reject unsupported stiffness rather than
        // applying a timestep outside the bound.
        if(!(dt*stiffness<=128.))throw std::invalid_argument("track contact needs smaller timestep");
        const int n=std::max({1,int(std::ceil(dt*480.)),int(std::ceil(dt*stiffness))});
        const double substep=dt/n;
        for(int k=0;k<n;++k){
            Force sum{};
            std::array<double,2> pull{};
            for(std::size_t i=0;i<2*N;++i){
                const auto& p=patches[i];
                if(!p.normal)continue;
                const int side=int(i/N);
                double slip=v.belt[side]-(v.forward-v.yaw*p.right);
                double lateral=v.right+v.yaw*p.forward;
                double use=0.;
                auto f=reaction(p,slip,lateral,use);
                out.peakUse=std::max(out.peakUse,use);
                out.shear[side]+=std::abs(slip)*p.normal/n;
                out.lateral[side]+=std::abs(lateral)*p.normal/n;
                out.heat+=substep*(slip*f.forward-lateral*f.right);
                sum.forward+=f.forward;sum.right+=f.right;sum.yaw+=f.yaw;
                pull[side]+=f.forward;
            }
            out.ground.forward+=sum.forward/n;out.ground.right+=sum.right/n;out.ground.yaw+=sum.yaw/n;
            for(int j=0;j<2;++j){
                const double free=v.belt[j]+substep*invB*(command.motor[j]-pull[j]);
                auto hold=[](double x,double decel){return x-std::clamp(x,-decel,decel);};
                const double roll=hold(free,resistance[j]*invB*substep);
                const double end=hold(roll,command.brake*invB*substep);
                out.rollingLoss+=.5*spec.beltInertia*(free*free-roll*roll);
                out.brakeLoss+=.5*spec.beltInertia*(roll*roll-end*end);
                out.travel[j]+=(v.belt[j]+end)*(.5*substep);
                v.belt[j]=end;
            }
            const double a=v.forward+substep*invM*(sum.forward+external.forward);
            const double b=v.right+substep*invM*(sum.right+external.right);
            v.yaw+=substep*invI*(sum.yaw+external.yaw);
            const double c=std::cos(v.yaw*substep),s=std::sin(v.yaw*substep);
            v.forward=c*a+s*b;v.right=c*b-s*a;
        }
        for(int side=0;side<2;++side)if(out.weight[side]>0.){
            out.shear[side]/=out.weight[side];out.lateral[side]/=out.weight[side];
        }
        return out;
    }
};
}
