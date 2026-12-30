#include "World/Celestial.hpp"
#include "Test.hpp"
#include <cmath>
#include <limits>
#include <stdexcept>

using ge::math::Vec3;
using ge::math::WorldPosition;
using namespace ge::world::space;

namespace {
bool near(double a,double b,double tolerance){return std::abs(a-b)<=tolerance;}
bool near(Vec3 a,Vec3 b,double tolerance){return ge::math::length(a-b)<=tolerance;}
}

TEST(celestial,wgs84_axes){
    CHECK(to_ecef({}).x==6378137. && earth_inverse_flattening==298.257223563);
    CHECK(near(earth_semiminor_m,6356752.314245179,1.e-8));
    CHECK(near(to_ecef({0.,90.,0.}),{0.,earth_semimajor_m,0.},1.e-8));
    CHECK(near(to_ecef({0.,180.,0.}),{-earth_semimajor_m,0.,0.},1.e-8));
    CHECK(to_ecef({90.,120.,0.})==Vec3{0.,0.,earth_semiminor_m});
    const auto pole=from_ecef({0.,0.,-earth_semiminor_m-500.});
    CHECK(pole.latitude_deg==-90. && pole.longitude_deg==0. && near(pole.height_m,500.,1.e-8));
    CHECK(from_ecef(to_ecef({0.,180.,0.})).longitude_deg==-180.);
}

TEST(celestial,wgs84_round_trips){
    for(double height:{-1000000.,-11.,0.,.001,8849.,400000.,35786000.,1.e12}){
        for(double latitude:{-89.99999999,-67.,-17.,0.,43.,89.99999999}){
            for(double longitude:{-179.99999999,-90.,0.,29.,179.99999999,539.}){
                const Geodetic input{latitude,longitude,height};
                const auto cartesian=to_ecef(input);
                const auto decoded=from_ecef(cartesian);
                const double tolerance=height>1.e9?.001:5.e-8;
                CHECK(near(decoded.latitude_deg,latitude,2.e-12));
                CHECK(near(std::remainder(decoded.longitude_deg-longitude,360.),0.,2.e-12));
                CHECK(near(decoded.height_m,height,tolerance));
                CHECK(near(to_ecef(decoded),cartesian,tolerance));
            }
        }
    }
}

TEST(celestial,local_frame_and_spin){
    const SurfaceFrame frame({0.,0.,0.});
    CHECK(near(frame.to_ecef({1.,2.,3.}),{earth_semimajor_m+2.,1.,-3.},1.e-10));
    CHECK(near(frame.to_local(frame.to_ecef({1.,2.,3.})),{1.,2.,3.},1.e-10));
    const SurfaceFrame high({27.,179.999,1.e17});
    const Vec3 tiny{.001,.002,-.001};
    CHECK(near(high.world_position(tiny).relative_to(high.world_position({})),high.offset_ecef(tiny),1.e-12));
    const Vec3 x{1.,0.,0.};
    CHECK(near(fixed_to_inertial(x,earth_sidereal_seconds/4.),{0.,1.,0.},2.e-15));
    CHECK(near(fixed_to_inertial(x,earth_sidereal_seconds/4.,-earth_sidereal_seconds),{0.,-1.,0.},2.e-15));
    CHECK(near(fixed_to_inertial(x,earth_sidereal_seconds,earth_sidereal_seconds),x,2.e-15));
    const Vec3 p{1.e5,2.e7,-3.e6};
    const auto inertial=fixed_to_inertial(p,-1.e18,earth_sidereal_seconds,23.44);
    CHECK(near(inertial_to_fixed(inertial,-1.e18,earth_sidereal_seconds,23.44),p,1.e-8));
}

TEST(celestial,solar_system_and_handoff){
    auto system=solar_system();
    CHECK(system.size()==10);
    const auto sun=system.find("Sun").value(),earth=system.find("Earth").value(),moon=system.find("Moon").value();
    CHECK(system.at(earth).parent==sun && system.at(moon).parent==earth);
    CHECK(system.find("Mercury") && system.find("Venus") && system.find("Mars") && system.find("Jupiter"));
    CHECK(system.find("Saturn") && system.find("Uranus") && system.find("Neptune"));
    constexpr double time=8321506.25;
    const auto earth_center=system.center(earth,time);
    CHECK(near(ge::math::length(earth_center.relative_to(system.center(sun,time))),system.at(earth).orbit_radius_m,.0001));
    CHECK(near(ge::math::length(system.center(moon,time).relative_to(earth_center)),384400000.,1.e-6));
    CHECK(!near(system.center(earth,time+86400.).relative_to(earth_center),{},100.));
    const auto neptune=system.find("Neptune").value();
    const auto moonlet=system.add({"Explorer Moon",neptune,1000.,4.e7,5.e6,5.e6});
    const auto destination=system.position(moonlet,{1000.,0.,0.},time);
    CHECK(ge::math::length(destination.relative_to(earth_center))>4.e12);
    const auto camera=destination.moved({.001,0.,0.});
    CHECK(near(system.relative(moonlet,{1000.,0.,0.},time,camera),{-.001,0.,0.},1.e-12));
    const SurfaceFrame surface({31.,121.,100.});
    for(BodyId id=0;id<system.size();++id){
        auto equator=system.surface(id,{0,0,0});
        auto ground=system.surface_position(id,equator,{},time);
        CHECK(near(ge::math::length(ground.relative_to(system.center(id,time))),system.at(id).radius_m,1.e-5));
    }
    test::throws<std::invalid_argument>([&]{static_cast<void>(system.surface_position(moon,surface,{},time));});
    const auto origin=system.surface_position(earth,surface,{},time);
    const auto offset=system.surface_position(earth,surface,{.001,0.,0.},time).relative_to(origin);
    CHECK(near(ge::math::length(offset),.001,1.e-12));
}

TEST(celestial,validation){
    constexpr double nan=std::numeric_limits<double>::quiet_NaN();
    constexpr double inf=std::numeric_limits<double>::infinity();
    test::throws<std::invalid_argument>([&]{to_ecef({90.01,0.,0.});});
    test::throws<std::invalid_argument>([&]{to_ecef({0.,nan,0.});});
    test::throws<std::invalid_argument>([&]{to_ecef({0.,0.,-1000001.});});
    test::throws<std::invalid_argument>([&]{from_ecef({});});
    test::throws<std::invalid_argument>([&]{from_ecef({0.,inf,0.});});
    test::throws<std::invalid_argument>([&]{fixed_to_inertial({},nan);});
    auto system=solar_system();
    test::throws<std::out_of_range>([&]{static_cast<void>(system.center(no_parent,0.));});
    test::throws<std::invalid_argument>([&]{static_cast<void>(system.center(0,inf));});
    test::throws<std::invalid_argument>([&]{system.add({"Earth",0,100.,1000.,1.});});
    test::throws<std::invalid_argument>([&]{system.add({"Invalid",99,100.,1000.,1.});});
    CHECK(system.size()==10 && !system.find("Invalid"));
}
