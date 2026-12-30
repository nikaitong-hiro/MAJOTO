#pragma once
#include "Core/Math.hpp"
#include "Physics/PanelSystem.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace ge::physics {
// Linear, steady, planar lifting surface. X right, Y up, Z downstream.
// Camber slopes enter the boundary condition on the projected planform.
// Each horseshoe has a bound quarter-chord leg and two infinite wake legs.
class VortexLattice {
public:
    using V=math::Vec3;
    struct Strip {
        double centre{},width{},area{},circulation{},lift{},downwash{},drag{};
    };
    struct Result {
        std::vector<Strip> strips;
        // Integral of the linear pressure jump per horseshoe. Span-major,
        // leading edge first. Sum over chord recovers each strip lift.
        std::vector<double> panelLift;
        double area{},lift{},drag{},roll{},maxResidual{};
    };
private:
    struct Panel {V a,b,control;double slope;};
    static constexpr double kernel=1./(4.*std::numbers::pi);
    static void require(bool ok){
        if(!ok)throw std::invalid_argument("invalid vortex lattice geometry or flow");
    }
    static double vertical(const Panel& p,V at){
        auto r=at-p.a,s=at-p.b;
        const double u=std::sqrt(dot(r,r)),v=std::sqrt(dot(s,s));
        const double den=u*v*(u*v+dot(r,s));
        require(den>0&&r.x!=0&&s.x!=0);
        const double bound=cross(r,s).y*(u+v)/den;
        const double wake=(1.+s.z/v)/s.x-(1.+r.z/u)/r.x;
        return kernel*(bound+wake);
    }
public:
    // Positive downwash points towards -Y. At the Trefftz plane the
    // semi-infinite trailing legs induce twice this velocity.
    static double downwash(std::span<const Strip> strips,double x){
        double w=0;
        for(auto& s:strips){
            double a=x-s.centre+.5*s.width,b=x-s.centre-.5*s.width;
            require(s.width>0&&a!=0&&b!=0);
            w+=s.circulation*(1./a-1./b);
        }
        require(std::isfinite(w));
        return kernel*w;
    }
    // (nx+1) columns with (nz+1) nodes per column, leading edge first.
    // Angle in radians, velocities in m/s, density in kg/m^3, forces in N.
    static Result solve(std::span<const V> grid,int nx,int nz,double speed,double rho,double incidence){
        require(nx>0&&nz>0&&nx<=1536/nz&&grid.size()==std::size_t((nx+1)*(nz+1)));
        require(std::isfinite(speed)&&speed>0&&std::isfinite(rho)&&rho>0&&std::isfinite(incidence));
        const int n=nx*nz;
        Result out;
        out.strips.resize(nx);
        std::vector<Panel> panels;
        panels.reserve(n);
        auto point=[&](int i,int j){return grid[i*(nz+1)+j];};
        for(auto v:grid)require(std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z));
        for(int i=0;i<nx;++i){
            auto& row=out.strips[i];
            const double left=point(i,0).x,right=point(i+1,0).x;
            row.centre=.5*(left+right);row.width=right-left;
            require(row.width>0);
            for(int j=0;j<nz;++j){
                V a=point(i,j),b=point(i+1,j),c=point(i,j+1),d=point(i+1,j+1);
                require(c.x==left&&d.x==right&&c.z>a.z&&d.z>b.z);
                const double dz=.5*((c.z-a.z)+(d.z-b.z));
                const double slope=.5*((c.y-a.y)+(d.y-b.y))/dz;
                row.area+=dz*row.width;
                panels.push_back({{left,0,.75*a.z+.25*c.z},{right,0,.75*b.z+.25*d.z},
                                  {row.centre,0,.5*(a.z+b.z)+.75*dz},slope});
            }
            out.area+=row.area;
        }
        std::vector<double> matrix(n*n),rhs(n);
        for(int i=0;i<n;++i){
            rhs[i]=speed*(panels[i].slope-incidence);
            for(int j=0;j<n;++j)matrix[i*n+j]=vertical(panels[j],panels[i].control);
        }
        auto gamma=panel::solveDense(matrix,rhs);
        out.panelLift.resize(n);
        for(int i=0;i<n;++i){
            out.panelLift[i]=rho*speed*gamma[i]*out.strips[i/nz].width;
            double residual=-rhs[i];
            for(int j=0;j<n;++j)residual+=matrix[i*n+j]*gamma[j];
            require(std::isfinite(residual));
            out.maxResidual=std::max(out.maxResidual,std::abs(residual));
            out.strips[i/nz].circulation+=gamma[i];
        }
        for(auto& s:out.strips){
            s.downwash=downwash(out.strips,s.centre);
            s.lift=rho*speed*s.circulation*s.width;
            s.drag=rho*s.downwash*s.circulation*s.width;
            out.lift+=s.lift;out.drag+=s.drag;out.roll+=s.lift*s.centre;
        }
        require(std::isfinite(out.area+out.lift+out.drag+out.roll));
        return out;
    }
};
}
