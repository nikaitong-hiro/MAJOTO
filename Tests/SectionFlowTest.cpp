#include "Physics/SectionFlow.hpp"
#include <iostream>
#include <limits>

using Flow=ge::physics::SectionFlow;
using P=Flow::Point;
using Body=Flow::Body;
constexpr double pi=std::numbers::pi;
void check(bool b){if(!b)throw std::runtime_error("section flow invariant");}
void near(double x,double y,double tol=1.e-8){
    if(!(std::abs(x-y)<tol)){std::cerr<<"got "<<x<<" expected "<<y<<" tolerance "<<tol<<std::endl;check(false);}
}
Body circle(int n){
    Body shape;shape.lifting=false;
    for(int i=0;i<n;++i)shape.points.push_back({std::cos(2*pi*i/n),std::sin(2*pi*i/n)});
    return shape;
}
// Map a circle touching the Joukowski critical point to a cusped,
// symmetric lifting profile. Exact circulation is -4 pi U R sin(alpha).
Body joukowski(int n,double size=1.,P shift={}){
    Body shape;
    for(int i=0;i<n;++i){
        double x=1.08*std::cos(2*pi*i/n)-.08,y=1.08*std::sin(2*pi*i/n);
        double k=1./(x*x+y*y);
        shape.points.push_back(shift+P{x*(1.+k),y*(1.-k)}*size);
    }
    return shape;
}
int main()try{
    constexpr double U=16.,rho=1.225,alpha=.07;
    auto run=[](Body body,double incidence=.07,double speed=16.){
        return Flow::solve(std::span(&body,1),speed,rho,incidence);
    };
    double last=1.,error=1.;
    for(int n:{32,64,128,256,512,1024}){
        auto f=run(circle(n),0.);
        near(f.normalError,0.);near(f.lift,0.);near(f.drag,0.);near(f.parts[0].flux,0.);
        check(f.inside({.1,.1})&&!f.inside({1.05,.1}));
        for(auto& v:f.faces)near(v.cp,1.-4.*v.normal.y*v.normal.y,1.e-7);
        double d=std::abs(f.velocity({0.,2.}).x/U-1.25);
        std::cout<<"circle "<<n<<" surface Cp exact, exterior speed/U error "<<d<<std::endl;
        check(d<last);last=d;
        auto a=run(joukowski(n));near(a.normalError,0.);near(a.kuttaError,0.);
        auto exact=rho*U*U*4*pi*1.08*std::sin(alpha);
        double rel=std::abs(a.lift/exact-1.);
        std::cout<<"mapped profile "<<n<<" lift "<<a.lift<<" exact "<<exact<<" rel "<<rel
                 <<" flux "<<a.parts[0].flux<<" drag "<<a.drag<<std::endl;
        check(rel<error);error=rel;
    }
    check(last<.002&&error<.035);
    auto profile=joukowski(96);
    auto neutral=run(profile,0.),normal=run(profile),negative=run(profile,-alpha);
    near(neutral.lift,0.);near(normal.lift,-negative.lift);
    near(normal.lift*4.,run(profile,alpha,U*2.).lift);
    near(normal.lift*3.,run(joukowski(96,3.,{-.2,3.})).lift);
    std::reverse(profile.points.begin()+1,profile.points.end());
    near(normal.lift,run(profile).lift);
    Body pair[]={profile,joukowski(64,.21,{2.48,-.32})};
    auto multi=Flow::solve(pair,U,rho,alpha);
    near(multi.normalError,0.);near(multi.kuttaError,0.);
    for(auto& part:multi.parts)near(multi.faces[part.start].cp,multi.faces[part.end-1].cp);
    check(std::abs(multi.parts[0].lift-normal.lift)>.1&&std::abs(multi.parts[1].circulation)>.001);
    std::swap(pair[0],pair[1]);
    near(Flow::solve(pair,U,rho,alpha).lift,multi.lift);
    near(Flow::gap({0.,0.},{1.,2.},{0.,2.},{1.,0.}),0.);
    near(Flow::gap({0.,0.},{1.,0.},{.5,.05},{1.5,.2}),.05);
    int bad=0;
    auto invalid=[&](Body b){
        Body shapes[]={circle(32),b};
        try{(void)Flow::solve(shapes,U,rho,alpha);}catch(const std::invalid_argument&){++bad;}
    };
    invalid(joukowski(32));invalid(joukowski(32,.1));
    invalid(Body{{{2.,0.},{4.,2.},{4.,0.},{2.,1.}}});
    invalid(Body{{{2.,0.},{4.,2.},{4.,2.},{2.,1.}}});
    invalid(Body{});invalid(Body{{{2.,0.},{3.,1.},{4.,std::numeric_limits<double>::quiet_NaN()}}});
    try{(void)run(profile,0.,0.);}catch(const std::invalid_argument&){++bad;}
    check(bad==7);
    std::cout<<"PASS external field, two bodies, symmetry, scale, winding, topology and invalid input\n";
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
