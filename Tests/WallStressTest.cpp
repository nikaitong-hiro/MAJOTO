#include "Physics/FlowBox.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using B=ge::physics::FlowBox;
using V=B::V;
using namespace ge::math;
void check(bool ok,const char* issue){if(!ok)throw std::runtime_error(issue);}
void balanced(const B::Report& r){
    check(length(r.fluidShear+r.shear)<1.e-9,"wall impulse");
    check(length(r.fluidShearMoment+r.shearMoment)<1.e-9,"wall torque");
    check(r.dissipatedW>=0.&&std::abs(r.fluidW+r.surfaceW+r.dissipatedW)<1.e-8,"power split");
    check(r.force==r.pressureForce+r.shear&&r.moment==r.pressureMoment+r.shearMoment,"load split");
    check(r.maxCourant<=.94001,"combined stability");
}
void law(){
    constexpr double rho=1.21,mu=1.85e-5,h=.19;
    double worst=0.;
    // Generate independent points via the forward law, not a second inverter.
    for(int j=1;j<=3100;j++){
        double u=j*.01,x=u*.41;
        const double y=u+(std::exp(x)-1.-x-x*x*.5-x*x*x/6.)/9.8;
        const double frictionSpeed=y*mu/(rho*h);
        const double slip=u*frictionSpeed;
        double got=B::friction(slip,h,rho,mu)*slip;
        worst=std::max(worst,std::abs(got/(rho*frictionSpeed*frictionSpeed)-1.));
    }
    check(worst<5.e-6,"inverse Spalding table");
    check(B::friction(0.,h,rho,mu)==mu/h,"viscous sublayer");
    std::cout<<"PASS 3100 wall states max relative error "<<worst<<"\n";
}
void driven(B::Execution path){
    B box(16,10,12,.25,path);
    std::vector<unsigned char> mask(16*10*12);
    for(int z=3;z<9;z++)for(int x=4;x<12;x++)mask[z*160+x]=1;
    box.mask(mask);box.reset({});
    const V about{-.2,1.,.23};
    const double mu=1.8e-5,rho=1.25;
    std::vector<V> wall(box.wallCount());
    int patches=0;
    for(int i=0;i<box.wallCount();i++)if(box.wall(i).normal.y<0.){
        wall[i]={4.,0.,-3.};patches++;
    }
    check(patches==48,"plate area");
    auto other=box,rest=box,normal=box;
    const auto r=box.advance({},rho,.01,about,60,{mu,wall});
    balanced(r);
    const V force=V{-4.,0.,3.}*(B::friction(5.,.125,rho,mu)*3.);
    check(length(r.shear-force)<1.e-10&&r.movingFaces==patches,"plate stress");
    check(length(r.shearMoment-cross(V{0.,.25,0.}-about,force))<1.e-10,"surface moment");
    check(r.surfaceW<0.&&r.dissipatedW>0.&&r.fluidW==0.&&box.wallLeak()==0.,"work sign");
    const auto a=other.advance({},rho,.01,{},60,{mu,wall});
    check(length(r.moment-a.moment+cross(about,r.force))<1.e-9,"translated reference");
    check(rest.advance({},rho,.01,about,60,{mu,{}}).force==V{},"still fluids");
    for(int i=0;i<box.wallCount();i++)wall[i]=normal.wall(i).normal*4.;
    check(normal.advance({},rho,.01,about,60,{mu,wall}).force==V{},"normal motion ignored");
    check(box.velocity({.125,.375,.125}).x>0.&&box.velocity({.125,.375,.125}).z<0.,"no air reaction");
    std::cout<<"PASS moving plate force "<<r.shear.x<<" "<<r.shear.z<<" surface W "<<r.surfaceW<<'\n';
}
int main()try{
    law();driven(B::Execution::serial);driven(B::Execution::automatic);
    B a(24,12,16,.18),serial(24,12,16,.18,B::Execution::serial);
    std::vector<unsigned char> mask(24*12*16);
    for(int k=5;k<10;k++)for(int j=0;j<5;j++)for(int i=8;i<12;i++)mask[(k*12+j)*24+i]=1;
    const V wind{16.,0.,-11.};
    for(B* b:{&a,&serial}){b->mask(mask);b->reset(wind);b->condition(120);}
    auto original=a;auto noShear=a;
    auto r=original.advance(wind,1.22,.022),q=noShear.advance(wind,1.22,.022,{},16,{});
    check(r.force==q.force&&r.shear==V{}&&r.fluidW==0.,"opt out");
    std::vector<V> walls(a.wallCount());
    for(int i=0;i<a.wallCount();i++)walls[i]=V{0.,0.,i%2?4.:-1.};
    std::vector<V> perFace(walls.size());
    for(int k=0;k<55;k++){
        const auto j=a.advance(wind,1.22,.022,{},22,{1.7e-5,walls,perFace});
        V sum{},moment{};
        double power=0.;
        for(int f=0;f<a.wallCount();f++){
            const auto face=a.wall(f);
            check(dot(face.normal,perFace[f])==0.,"normal traction leak");
            sum=sum+perFace[f];moment=moment+cross(face.centre,perFace[f]);
            power+=dot(walls[f],perFace[f]);
        }
        check(length(sum-j.shear)<1.e-10&&length(moment-j.shearMoment)<1.e-10&&
            std::abs(j.surfaceW-power)<1.e-9,"per face scatter and power");
        const auto v=serial.advance(wind,1.22,.022,{},22,{1.7e-5,walls});
        balanced(j);
        check(j.substeps>=3&&j.shear==v.shear&&j.moment==v.moment&&j.force==v.force&&
            j.fluidW==v.fluidW&&a.wallLeak()==0.&&j.maxYplus>0.,"serial / parallel");
    }
    auto rejects=[&](B::Skin skin){
        try{a.advance(wind,1.22,.01,{},16,skin);return false;}catch(const std::invalid_argument&){return true;}
    };
    const auto initial=a.velocity({.2,.25,1.});
    check(rejects({-1.,{}})&&rejects({0.,walls}),"wall properties");
    check(rejects({1.e-5,walls,walls}),"output alias");
    walls.front().x=std::numeric_limits<double>::quiet_NaN();
    check(rejects({1.e-5,walls}),"invalid speed");
    walls.pop_back();check(rejects({1.e-5,walls}),"wrong wall count");
    check(initial==a.velocity({.2,.25,1.}),"failed call mutated flow");
    std::cout<<"PASS multistep wall traction, surface power, pressure reference and invalid input\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
