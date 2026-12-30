#include "Physics/FlowPose.hpp"
#include <iostream>
#include <limits>
using namespace ge::physics;
using namespace ge::math;
namespace {
void require(bool ok){if(!ok)throw std::runtime_error("moving boundary invariant");}
template<class F>void rejects(F f){try{f();}catch(const std::invalid_argument&){return;}require(false);}
void exercise(FlowBox::Execution path){
    FlowBox a(24,16,24,.25,path);
    std::vector<unsigned char> block(24*16*24),posed;
    auto index=[](int i,int j,int k){return (k*16+j)*24+i;};
    for(int k=8;k<16;k++)for(int j=4;j<10;j++)for(int i=10;i<14;i++)block[index(i,j,k)]=1;
    FlowPose t;
    t.raster(a,block,posed);require(block==posed);
    t.offset={.25,-.5,0};t.raster(a,block,posed);
    require(posed[index(14,2,8)]&&!posed[index(10,4,8)]&&std::count(posed.begin(),posed.end(),1)==192);
    t={{0,0,-1},{0,1,0},{1,0,0},{}};
    t.raster(a,block,posed);
    require(posed[index(8,4,10)]&&!posed[index(10,4,8)]&&std::count(posed.begin(),posed.end(),1)==192);
    t.z=t.y;rejects([&]{t.raster(a,block,posed);});
    a.mask(block);
    const Vec3 cg{0.,1.75,0.};
    a.reset({});
    FlowBox::Skin skin{};
    skin.boundary={{.2,.5,-.35},{.2,-.4,.5},cg};
    const auto r=a.advance({},1.225,.008,cg,160,skin);
    require(r.normalFaces>100&&r.normalPeak>.5&&a.wallLeak()==0&&r.after<r.before*.02);
    double w=0.;
    for(int i=0;i<a.wallCount();i++){
        auto face=a.wall(i);
        const double v=dot(skin.boundary.at(face.centre),face.normal);
        require(std::abs(v-a.normalVelocity(i))<1.e-7);
        w+=a.normalVelocity(i)*a.pressure(face.centre-face.normal*.125)*.0625;
    }
    const double rigid=dot(skin.boundary.linear,r.force)+dot(skin.boundary.angular,r.moment);
    require(w<0.&&std::abs(r.pressureW-w)<1.e-7&&std::abs(w-rigid)<1.e-5);
    rejects([&]{(void)a.resampled(true);});
    auto bad=skin;bad.boundary.linear.y=std::numeric_limits<double>::quiet_NaN();
    rejects([&]{a.advance({},1.,.01,cg,4,bad);});
    bad=skin;bad.boundary.angular.x=150.;
    rejects([&]{a.condition(32,bad.boundary);});
    require(a.wallLeak()==0.);
    a.condition(100,skin.boundary);require(a.wallLeak()==0.);
    const auto stop=a.advance({},1.225,.008,cg,120);
    require(stop.normalPeak==0.&&stop.pressureW==0.&&a.wallLeak()==0.&&stop.force.y>0.);
    for(double sign:{1.,-1.}){
        a.reset({});skin.boundary={{0,sign,0},{},cg};
        const auto start=a.advance({},1.,.01,cg,120,skin);
        require(start.force.y*sign<0.&&start.pressureW<0.&&start.normalFaces==64);
        a.mask(posed);a.condition(80,skin.boundary);require(a.wallLeak()==0.);
        a.mask(block);
    }
    {
        auto box=a;box.reset({});
        auto links=std::make_shared<FlowBox::Parts>();
        links->owner=block;
        links->rates[1].y={0.,.125,0.};
        links->rates[2].offset.y=-.25;
        for(int k=12;k<16;k++)for(int j=4;j<10;j++)for(int i=10;i<14;i++)
            links->owner[index(i,j,k)]=2;
        FlowBox::Skin articulated{};
        articulated.boundary.parts=links;articulated.boundary.extendVelocity=true;
        std::vector<Vec3> loads(box.wallCount());
        articulated.facePressure=loads;
        auto badSize=articulated;badSize.faceForce=loads;
        rejects([&]{box.advance({},1.,.01,{},20,badSize);});
        auto field=std::make_shared<FlowBox::Parts>();
        badSize=articulated;badSize.boundary.parts=field;
        rejects([&]{box.condition(20,badSize.boundary);});
        auto report=box.advance({15,0,0},1.,.04,cg,80,articulated);
        Vec3 sum{};double power=0.;
        for(int i=0;i<box.wallCount();i++){
            const auto f=box.wall(i);
            const double speed=f.centre.z<0.?f.centre.y*.125:-.25;
            require(box.normalVelocity(i)==speed*f.normal.y);
            sum=sum+loads[i];power+=speed*loads[i].y;
        }
        require(report.substeps>1&&length(sum-report.pressureForce)<1.e-8&&std::abs(power-report.pressureW)<1.e-8);
        auto next=std::make_shared<FlowBox::Parts>(*links);next->owner=posed;
        next->rates[1].offset.y=std::numeric_limits<double>::quiet_NaN();
        rejects([&]{box.remap(posed,32,next);});
        require(box.wallLeak()==0.&&box.solidCount()==192);
        next->rates[1].offset.y=0.;
        require(box.remap(posed,32,next).covered>0&&box.wallLeak()==0.);
        box.advance({},1.,.01);require(box.wallLeak()==0.);
    }
    a.reset({1,0,0});auto b=a;
    auto p=a.advance({1,0,0},1.,.01),q=b.advance({1,0,0},1.,.01,{},16,{});
    require(length(p.force-q.force)==0.&&a.wallLeak()==0.);
    std::cout<<"vectorized="<<a.vectorized()<<" pressure work="<<w<<" W, error="<<w-rigid<<" W\n";
}
}
int main(){exercise(FlowBox::Execution::serial);exercise(FlowBox::Execution::automatic);}
