#include "Physics/VortexLattice.hpp"
#include <iostream>
#include <limits>
using Solver=ge::physics::VortexLattice;
using V=Solver::V;
void check(bool v){if(!v)throw std::runtime_error("lattice check");}
std::vector<V> flat(int n,int m,double span){
    std::vector<V> grid;
    for(int i=0;i<=n;++i)for(int j=0;j<=m;++j)
        grid.push_back({span*(double(i)/n-.5),0.,double(j)/m});
    return grid;
}
int main(){
    constexpr double U=16.,rho=1.225,alpha=.05,pi=std::numbers::pi;
    auto single=Solver::solve(flat(1,1,2.),1,1,U,rho,alpha);
    const double response=(4./std::sqrt(1.25)+2.*(1.+.5/std::sqrt(1.25)))/(4.*pi);
    check(std::abs(single.strips[0].circulation-U*alpha/response)<1.e-10);
    auto wide=Solver::solve(flat(1,8,100000),1,8,U,rho,alpha);
    const double slope=wide.lift/(.5*rho*U*U*wide.area*alpha);
    std::cout<<"wide wing CL slope "<<slope<<std::endl;
    check(std::abs(slope-2.*pi)<.001);
    auto plate=flat(32,4,8.);
    auto run=[&](double speed,double a){return Solver::solve(plate,32,4,speed,rho,a);};
    auto clean=run(U,0.),left=run(U,alpha),right=run(U,-alpha),fast=run(2*U,alpha);
    check(clean.lift==0&&clean.drag==0&&left.lift>0&&left.drag>0&&left.area==8.);
    check(std::abs(left.roll)<1.e-8&&left.maxResidual<1.e-10);
    check(std::abs(left.lift+right.lift)<1.e-8&&std::abs(left.drag-right.drag)<1.e-8);
    check(std::abs(fast.lift-4*left.lift)<1.e-8&&std::abs(fast.drag-4*left.drag)<1.e-8);
    for(auto& v:plate){v.z+=3.75;v.y+=7.;}
    check(std::abs(run(U,alpha).lift-left.lift)<1.e-8);
    // Only the inboard port trailing edge moves. Both the opposite
    // half-wing and the untouched tip must respond through induction.
    for(int i=7;i<=13;++i)plate[i*5+4].y-=.04;
    auto local=run(U,0.);
    double remote=0;
    for(int i=16;i<32;++i)remote+=local.strips[i].lift;
    std::cout<<"deflection lift "<<local.lift<<" starboard "<<remote<<" N"<<std::endl;
    check(local.lift>remote&&remote>0&&local.strips[0].lift>0&&local.roll<0);
    // Elliptical circulation of amplitude 2 and span 8, analytical
    // lifting-line downwash = Gamma(0) / (2 * span) = 0.125 m/s.
    for(int n:{32,128,512}){
        std::vector<Solver::Strip> ref(n);
        for(int i=0;i<n;++i){
            double x=8.*((i+.5)/n-.5);
            auto& s=ref[i];s.width=8./n;s.centre=x;
            s.circulation=2.*std::sqrt(1.-x*x/16.);
        }
        double worst=0;
        for(int i=n/4;i<3*n/4;++i)worst=std::max(worst,std::abs(Solver::downwash(ref,ref[i].centre)-.125));
        std::cout<<"elliptic wake n="<<n<<" max error "<<worst<<std::endl;
        check(worst<.012);
        if(n==512)check(worst<.0001);
    }
    double prev=0,gap=1.e6;
    for(int n:{8,16,32,64}){
        auto a=Solver::solve(flat(n,4,8),n,4,U,rho,alpha);
        double value=a.lift/(.5*rho*U*U*a.area*alpha);
        std::cout<<"rectangle n="<<n<<" slope "<<value<<" residual "<<a.maxResidual<<std::endl;
        check(value>4.&&value<2.*pi&&std::abs(value-prev)<gap);
        gap=std::abs(value-prev);prev=value;
    }
    int bad=0;
    auto reject=[&](int n,int m,double v){
        try{(void)Solver::solve(plate,n,m,v,rho,0.);}
        catch(const std::invalid_argument&){++bad;}
    };
    reject(32,4,0);reject(0,4,U);reject(32,1,U);reject(1600,1,U);
    plate[1]=plate[0];reject(32,4,U);
    plate[0].z=std::numeric_limits<double>::quiet_NaN();reject(32,4,U);
    check(bad==6);
    std::cout<<"PASS linear surface, nonlocal response, wake, refinement and invalid inputs\n";
}
