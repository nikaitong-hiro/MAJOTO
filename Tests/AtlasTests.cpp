#include "Test.hpp"
#include "World/Atlas.hpp"
#include <cmath>
#include <iostream>
using namespace ge::world::space;
TEST(atlas,registered_samples){
    EarthAtlas data(std::filesystem::path(GE_SOURCE)/"Content");
    CHECK(data.roads().size()==56290 && data.road_points().size()==703013 && data.cities().size()==7342);
    CHECK(data.sample(90,-170).meters==-4290 && data.sample(-90,120).meters==2810);
    CHECK(data.sample(30,90).meters==5029 && data.sample(30,90).land);
    CHECK(!data.sample(0,-160).land && data.sample(0,-160).meters==-4836);
    CHECK(data.sample(25,180).meters==data.sample(25,-180).meters);
    CHECK(std::abs(data.sample(65,0).meters-data.sample(65,360).meters)<1.e-7);
    CHECK(data.city_index("Beijing")==data.city_index("北京"));
    auto i=data.city_index("Tokyo");
    CHECK(data.nearest(data.cities()[i].location)==i);
    for(auto& strip:data.roads()){
        CHECK(strip.count>=2 && strip.start+strip.count<=data.road_points().size());
        for(auto& v:data.road_points().subspan(strip.start,strip.count)){
            CHECK(ge::math::length(v-strip.center)<=strip.radius && ge::math::length(v)>6.33e6);
        }
    }
    test::throws<std::invalid_argument>([&]{static_cast<void>(data.sample(91,0));});
    test::throws<std::invalid_argument>([&]{static_cast<void>(data.city_index("Unknown-Place-0"));});
    std::cout<<"Elevation 4320x2160 / WGS84 / cities="<<data.cities().size()<<" roads="<<data.roads().size()
             <<" points="<<data.road_points().size()<<"\n";
}
TEST(atlas,surface_orbit_return){
    const auto catalog=solar_system();
    const auto earth=*catalog.find("Earth");
    double worst=0.;
    for(double lat:{-90.,-63.,0.,39.,90.}) for(double lon:{-180.,-179.9,19.,122.,179.999,180.}){
        auto frame=catalog.surface(earth,{lat,lon,0});
        for(double h:{1.,50.,400000.,36000000.,400000.,1.}){
            auto anchor=catalog.surface_position(earth,frame,{0,h,0},234567.12);
            auto center=catalog.center(earth,234567.12);
            auto fixed=inertial_to_fixed(anchor.relative_to(center),234567.12,
                catalog.at(earth).rotation_period_s,catalog.at(earth).obliquity_deg);
            auto loc=from_ecef(fixed);
            auto error=ge::math::length(to_ecef(loc)-frame.to_ecef({0,h,0}));
            worst=std::max(worst,error);
        }
    }
    std::cout<<"Surface / orbit / surface, position max (m) "<<worst<<"\n";
    CHECK(worst<1.e-6);
}
