#include "Animation/Footing.hpp"
#include "World/TerrainStream.hpp"
#include "Test.hpp"
#include <cmath>
#include <limits>
#include <stdexcept>
namespace {
using namespace ge::animation;
using namespace ge::math;
using namespace ge::world::space;
TEST(footing,local_patch_is_immutable){
    TerrainStream map(std::filesystem::path(GE_SOURCE)/"Content/Terrain/Yosemite.mjt",9);
    auto& l=map.layout();
    auto anchor=l.location({1536.,1536.});
    test::throws<std::logic_error>([&]{map.contact_patch(anchor);});
    auto [dx,dz]=l.cell_metres();
    map.focus(anchor,90.);
    anchor.height_m=map.ground(anchor.latitude_deg,anchor.longitude_deg).meters;
    auto reads=map.stats().reads;
    auto patch=map.contact_patch(anchor);
    for(int x=-10;x<=10;++x)for(int z=-10;z<=10;++z){
        auto sample=l.location({1536.+.099*x,1536.-.099*z});
        auto actual=map.ground(sample.latitude_deg,sample.longitude_deg).meters;
        CHECK(std::abs(*patch.height(.099*x*dx,.099*z*dz)+anchor.height_m-actual)<1.e-6);
    }
    CHECK(map.stats().reads==reads);
    CHECK(!patch.height(100000.,0.)&&!patch.height(NAN,0.));
    map.focus(l.location({0.,0.}),0.);
    CHECK(!map.contact_patch(l.location({0.,0.})).height(-.01,0.));
    CHECK(std::abs(*patch.height(0.,0.))<1.e-8);
    auto last=l.location({double(l.columns*TerrainStream::cells),double(l.rows*TerrainStream::cells)});
    map.focus(last,0.);
    auto end=map.contact_patch(last);
    CHECK(end.height(-.01,.01)&&!end.height(.01,0.));
}
struct Pair {
    std::array<std::array<Vec3,4>,2> sole{};
    std::array<LegPose,2> legs{};
    Pair(){
        for(int i=0;i<2;++i){
            const double x=i==0?-.13:.13,y=i==0?0.:.065;
            for(int j=0;j<4;++j)sole[i][j]={x+(j%2?.04:-.04),y,j<2?.08:-.17};
            legs[i]={{x,.98,0.},{x,.54,-.11},{x,.09+y,0.},sole[i]};
        }
    }
};
TEST(footing,fabric_follows_the_slope){
    auto ridge=[](double x,double z){return -.4*std::abs(x)+.22*z;};
    for(int i=-20;i<=20;++i){
        double x=i*.005;
        auto q=fabric_contact({x,-.21,.03},ridge);
        CHECK(q&&q->y>=ridge(q->x,q->z)+.002999&&q->z<.03);
    }
    CHECK(!fabric_contact({0,.2,0},ridge));
    CHECK(!fabric_contact({},[](double,double)->std::optional<double>{return {};}));
    test::throws<std::invalid_argument>([&]{fabric_contact({NAN,0,0},ridge);});
}
TEST(footing,stance_and_swing){
    Pair pose;
    for(int dx=-4;dx<=4;++dx)for(int dz=-4;dz<=4;++dz){
        auto hill=[&](double x,double z){return .1*(dx*x+dz*z);};
        auto result=place_feet(pose.legs,hill);
        CHECK(result);
        for(int i=0;i<2;++i){
            auto& leg=pose.legs[i];
            auto& foot=result->feet[i];
            auto hip=leg.hip+Vec3{0,result->root_y,0};
            CHECK(!foot.limited);
            CHECK(std::abs(length(foot.knee-hip)-length(leg.knee-leg.hip))<1.e-10);
            CHECK(std::abs(length(foot.ankle-foot.knee)-length(leg.ankle-leg.knee))<1.e-10);
            Vec3 axis=cross({0,1,0},foot.up);
            auto turn=Quaternion::axis_angle(unit(axis).value_or(Vec3{1,0,0}),std::atan2(length(axis),foot.up.y));
            for(auto src:leg.shoe){
                auto p=foot.ankle+turn.rotate(src-leg.ankle);
                CHECK(std::abs(p.y-hill(p.x,p.z)-.065*i)<1.e-9);
            }
        }
    }
}
TEST(footing,flight_missing_samples_and_limits){
    Pair p;
    auto empty=[](double x,double)->std::optional<double>{if(x>.15)return {};return .2;};
    CHECK(!place_feet(p.legs,empty));
    auto cliff=[](double x,double){return x*12.-.1;};
    auto airborne=place_feet(p.legs,cliff,0.);
    CHECK(airborne&&length(airborne->feet[1].ankle-p.legs[1].ankle)<1.e-9);
    auto steep=place_feet(p.legs,cliff);
    CHECK(steep&&steep->feet[0].limited&&steep->root_y>=-.27&&steep->feet[0].up.y>.81);
    test::throws<std::invalid_argument>([&]{place_feet(p.legs,cliff,1.1);});
    test::throws<std::invalid_argument>([&]{place_feet(p.legs,[](double,double){return NAN;});});
    p.legs[0].knee=p.legs[0].hip;
    test::throws<std::invalid_argument>([&]{place_feet(p.legs,cliff);});
}
}
