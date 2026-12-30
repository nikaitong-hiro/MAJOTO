#include "World/SurfaceWalk.hpp"
#include "Platform/Platform.hpp"
#include "Test.hpp"
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>

using namespace ge::world::space;

namespace {
Ground flat(double,double){return {0.,true};}

double distance(Geodetic a,Geodetic b){return ge::math::length(to_ecef(a)-to_ecef(b));}

struct Scratch {
    std::filesystem::path directory=std::filesystem::temp_directory_path()/
        ("majoto-walk-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::path file=directory/"walk.bin";
    Scratch(){CHECK(std::filesystem::create_directory(directory));}
    ~Scratch(){
        std::error_code error;
        std::filesystem::remove(file,error);
        std::filesystem::remove(directory,error);
    }
};
}

TEST(walk,flat_composed_ticks){
    SurfaceWalk combined(flat,{0.,0.,0.},450.,1.);
    SurfaceWalk split=combined;
    combined.look(0.,100.);
    split.look(0.,100.);
    CHECK(combined.state().heading_deg==90. && combined.state().pitch_deg==89.);
    combined.advance({1.,0.,false},240);
    for(int i=0;i<240;++i) split.advance({1.,0.,false});
    CHECK(combined.state()==split.state());
    CHECK(combined.state().tick==240 && combined.state().grounded);
    CHECK(combined.state().feet.longitude_deg>0. && std::abs(combined.state().feet.latitude_deg)<1.e-8);
    CHECK(std::abs(distance({},combined.state().feet)-9.)<1.e-6);

    SurfaceWalk diagonal(flat,{});
    diagonal.advance({1.,1.,false},240);
    CHECK(diagonal.state().feet.latitude_deg>0 && diagonal.state().feet.longitude_deg>0);
    CHECK(std::abs(distance({},diagonal.state().feet)-9.)<1.e-6);
}

TEST(walk,jump_and_falling){
    SurfaceWalk walk(flat,{});
    walk.advance({0.,0.,true},60);
    CHECK(walk.state().feet.height_m>1.2 && !walk.state().grounded && walk.state().vertical_speed_mps>0);
    walk.advance({0.,0.,true},180);
    CHECK(walk.state().feet.height_m==0 && walk.state().vertical_speed_mps==0 && walk.state().grounded);
    walk.advance();
    walk.advance({0.,0.,true});
    CHECK(walk.state().feet.height_m>0);

    const auto ledge=[](double,double lon){return Ground{lon>0.?-5.:0.,true};};
    SurfaceWalk falling(ledge,{},90.);
    falling.advance({1.,0.,false});
    CHECK(falling.state().feet.longitude_deg>0 && falling.state().feet.height_m<0 && !falling.state().grounded);
    falling.advance({},240);
    CHECK(falling.state().feet.height_m==-5. && falling.state().vertical_speed_mps==0. && falling.state().grounded);
}

TEST(walk,slopes_and_shore){
    const auto slope=[](double,double lon){return Ground{lon*111319.490793*.5,true};};
    SurfaceWalk uphill(slope,{},90.);
    uphill.advance({1.,0.,false},120);
    CHECK(std::abs(uphill.state().feet.height_m-2.25)<1.e-5 && uphill.state().grounded);
    const auto steep=[](double,double lon){return Ground{lon*111319.490793*2.,true};};
    SurfaceWalk blocked(steep,{},90.);
    blocked.advance({1.,0.,false},120);
    CHECK(blocked.state().feet.longitude_deg==0 && blocked.state().feet.height_m==0 && blocked.state().grounded);

    const auto shore=[](double,double lon){return Ground{0.,lon<=.00001};};
    SurfaceWalk coastal(shore,{},90.);
    coastal.advance({1.,0.,false},120);
    CHECK(coastal.state().feet.longitude_deg>.000009 && coastal.state().feet.longitude_deg<=.00001);
    const auto stopped=coastal.state().feet.longitude_deg;
    coastal.advance({1.,0.,true},120);
    CHECK(coastal.state().feet.longitude_deg==stopped);
}

TEST(walk,antimeridian_and_pole){
    const Geodetic east_date_line{0.,179.99999,0.};
    SurfaceWalk east(flat,east_date_line,90.);
    east.advance({1.,0.,false},120);
    CHECK(east.state().feet.longitude_deg<0.);
    CHECK(std::abs(distance(east_date_line,east.state().feet)-4.5)<1.e-6);

    const Geodetic near_north{89.99999,12.,0.};
    SurfaceWalk north(flat,near_north);
    north.advance({1.,0.,false},120);
    CHECK(north.state().feet.latitude_deg<near_north.latitude_deg);
    CHECK(std::abs(north.state().feet.longitude_deg+168.)<1.e-6);
    CHECK(std::abs(north.state().heading_deg-180.)<1.e-6);
    CHECK(std::abs(distance(near_north,north.state().feet)-4.5)<1.e-6);

    SurfaceWalk south(flat,{-90.,45.,0.},0.);
    south.advance({1.,0.,false},120);
    CHECK(south.state().feet.latitude_deg>-90. && std::abs(south.state().feet.longitude_deg-45.)<1.e-6);
}

TEST(walk,transactional_restore){
    SurfaceWalk source(flat,{17.,179.99999,0.},90.,-12.);
    source.advance({1.,0.,true},79);
    const auto saved=source.save();
    SurfaceWalk target(flat,{});
    target.restore(saved);
    CHECK(target.state()==source.state() && target.save()==saved);
    target.advance({1.,0.,true},180);
    source.advance({1.,0.,true},180);
    CHECK(target.state()==source.state() && target.state().grounded);

    const auto prior=target.save();
    auto damaged=saved;
    damaged[28]^=std::byte{1};
    test::throws<std::invalid_argument>([&]{target.restore(damaged);});
    damaged=saved;
    damaged[4]=std::byte{2};
    test::throws<std::invalid_argument>([&]{target.restore(damaged);});
    test::throws<std::invalid_argument>([&]{target.restore(std::span(saved).first(68));});
    CHECK(target.save()==prior);

    SurfaceWalk higher([](double,double){return Ground{5.,true};},{});
    const auto high_before=higher.save();
    test::throws<std::invalid_argument>([&]{higher.restore(saved);});
    CHECK(higher.save()==high_before);
}

TEST(walk,callback_rollback_and_file_guard){
    bool fail=false;
    unsigned queries=0;
    SurfaceWalk walk([&](double,double){
        if(fail && ++queries>4) throw std::runtime_error("test terrain failure");
        return Ground{0.,true};
    },{});
    const auto started=walk.save();
    fail=true;
    test::throws<std::runtime_error>([&]{walk.advance({1.,0.,false},120);});
    fail=false;
    CHECK(walk.save()==started);
    test::throws<std::invalid_argument>([&]{walk.look(std::numeric_limits<double>::infinity(),1.);});
    test::throws<std::invalid_argument>([&]{walk.advance({2.,0.,false});});
    CHECK(walk.save()==started);

    Scratch scratch;
    const std::vector<std::byte> other{std::byte{1},std::byte{2}};
    ge::platform::replace_file(scratch.file,other);
    test::throws<std::invalid_argument>([&]{walk.save_file(scratch.file);});
    CHECK(ge::platform::read_file(scratch.file,69)==other);
    CHECK(std::filesystem::remove(scratch.file));
    walk.save_file(scratch.file);
    walk.advance({1.,0.,false},120);
    walk.save_file(scratch.file);
    SurfaceWalk restored(flat,{});
    restored.load_file(scratch.file);
    CHECK(restored.state()==walk.state());
}
