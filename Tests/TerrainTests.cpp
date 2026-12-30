#include "World/TerrainStream.hpp"
#include "World/SurfaceWalk.hpp"
#include "Test.hpp"
#include <chrono>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace {
using namespace ge::world::space;
using Tile=TerrainStream::Tile;
namespace fs=std::filesystem;
const auto data=fs::path(GE_SOURCE)/"Content/Terrain/Yosemite.mjt";
struct Fixture {
    fs::path directory=fs::temp_directory_path()/("terrain-check-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path path=directory/"test.mjt";
    Fixture(){
        CHECK(fs::create_directory(directory));fs::copy_file(data,path);
        fs::copy_file(data.parent_path()/"Yosemite.low",directory/"test.low");
    }
    ~Fixture(){
        std::error_code ec;
        for(auto& p:{path,directory/"test.low",directory})fs::remove(p,ec);
    }
};
TEST(terrain,all_tiles_and_borders){
    TerrainStream world(data,9);
    const auto& layout=world.layout();CHECK(layout.columns==24&&layout.rows==20);
    CHECK(world.stats().resident==0);
    CHECK(!world.ground(0.,0.).land);
    for(int y=0;y<20;++y)for(int x=0;x<24;++x){
        const auto center=layout.location({128.*x+64.,128.*y+64.});
        world.focus(center,45);
        CHECK(world.resident({x,y})&&world.stats().resident<=9&&world.stats().in_flight==0);
        for(int i=0;i<=128;++i){
            if(x!=23)CHECK(world.detail({x,y},128,i)==world.detail({x+1,y},0,i));
            if(y!=19)CHECK(world.detail({x,y},i,128)==world.detail({x,y+1},i,0));
        }
        for(int i:{0,8,32,96,128})CHECK(world.detail({x,y},i,64)==world.coarse({128.*x+i,128.*y+64}));
    }
    auto last=layout.location({3072,2560});
    CHECK(std::abs(world.ground(last.latitude_deg,last.longitude_deg).meters-world.detail({23,19},128,128))<1.e-6);
    CHECK(std::abs(world.ground(37.74546,-119.5914).meters-1207.8)<.6);
    test::throws<std::invalid_argument>([&]{world.focus({0.,0.,0.},90);});
    test::throws<std::invalid_argument>([&]{world.ground(std::nan(""),0);});
    test::throws<std::invalid_argument>([&]{TerrainStream unsafe(data,8);});
}

TEST(terrain,turn_prefetch_and_jump){
    TerrainStream world(data);
    auto location=[&](int x,int y){return world.layout().location({128.*x+32.,128.*y+32.});};
    world.focus(location(12,12),90.);world.drain();
    CHECK(world.stats().resident==12&&world.stats().reads==12&&world.stats().prefetched==3);
    CHECK(world.resident({14,12})&&!world.resident({10,12}));
    world.focus(location(13,12),90.);world.drain();
    CHECK(world.stats().used==3&&world.stats().reads==15&&world.resident({15,12}));
    world.focus(location(13,12),-90.);world.drain();
    CHECK(!world.resident({15,12})&&world.resident({11,12}));
    for(int i=0;i<50;++i){
        auto p=location(i%2?6:15,i%2?6:15);world.focus(p,i*90.);
        CHECK(world.stats().resident<=12&&world.stats().in_flight<=3);
    }
    world.focus(location(18,15),360.);world.drain();
    CHECK(world.stats().resident==12&&world.stats().in_flight==0);
    CHECK(world.resident({18,17})&&!world.resident({6,6}));
}

TEST(terrain,walk_across_boundary_and_restore){
    TerrainStream world(data);
    auto start=world.layout().location({1535.65,1544.5});
    auto ground=[&](double lat,double lon){return world.ground(lat,lon);};
    world.focus(start,90.);world.drain();
    SurfaceWalk walk(ground,start,90.);
    CHECK(walk.state().grounded);
    walk.advance({1,0,false},48);
    auto snapshot=walk.save();
    walk.advance({1,0,false},192);
    auto expected=walk.state();CHECK(expected.tick==240&&expected.grounded);
    auto end=world.layout().grid(expected.feet.latitude_deg,expected.feet.longitude_deg);
    CHECK(end&&end->x>1536.5);
    CHECK(expected.feet.height_m==ground(expected.feet.latitude_deg,expected.feet.longitude_deg).meters);
    world.focus(expected.feet,90.);world.drain();CHECK(world.stats().used==3);
    world.focus(world.layout().location({32.,32.}),0.);
    walk.restore(snapshot);for(int i=0;i<192;++i)walk.advance({1,0,false});
    CHECK(walk.state()==expected);
}

TEST(terrain,chase_camera){
    TerrainStream map(data);
    auto loc=map.layout().location({1535.65,1544.5});
    loc.height_m=map.ground(loc.latitude_deg,loc.longitude_deg).meters;
    auto [dx,dz]=map.layout().cell_metres();
    CHECK(dx>8.&&dx<9.&&dz>10.&&dz<11.);
    CHECK(std::abs(map.camera_distance(loc,{0,2,0},{0,-1,0})-1.86)<1.e-8);
    CHECK(map.camera_distance(loc,{0,.1,0},{0,3,0})==0.);
    CHECK(map.camera_distance(loc,{0,2,0},{0,2,0})==0.);
    // Compare an oblique move across a shared tile edge against a dense independent sweep.
    const ge::math::Vec3 travel{dx*3.5,-8.,dz*2.1};
    double d=ge::math::length(travel);
    auto actual=map.camera_distance(loc,{0,3,0},travel+ge::math::Vec3{0,3,0});
    double reference=d;
    for(int i=0;i<=10000;++i){
        double t=i/10000.;
        auto p=map.layout().location({1535.65+3.5*t,1544.5-2.1*t});
        if(loc.height_m+3.-8.*t-map.ground(p.latitude_deg,p.longitude_deg).meters<=.14){reference=d*t;break;}
    }
    CHECK(actual>0.&&actual<d&&std::abs(actual-reference)<.005);
    auto edge=map.layout().location({.15,900.});
    edge.height_m=5000.;
    CHECK(std::abs(map.camera_distance(edge,{},{-4,0,0})-.15*dx)<.001);
    test::throws<std::invalid_argument>([&]{map.camera_distance(loc,{},{1,0,0},-1.);});
}
TEST(terrain,failed_read_preserves_ground){
    Fixture copy;
    // Damage just the last page. Reading near the opposite edge must still work.
    {std::fstream f(copy.path,std::ios::binary|std::ios::in|std::ios::out);
     f.seekg(-1,std::ios::end);char b{};f.get(b);f.seekp(-1,std::ios::end);f.put(char(b^1));CHECK(bool(f));}
    TerrainStream world(copy.path,9);
    const auto p=world.layout().location({1024.,1024.});
    world.focus(p,0);const auto before=world.ground(p.latitude_deg,p.longitude_deg);
    test::throws<std::runtime_error>([&]{world.focus(world.layout().location({3072.,2560.}),0);});
    CHECK(world.resident({8,8})&&world.stats().resident==9&&!world.resident({22,19}));
    CHECK(before.meters==world.ground(p.latitude_deg,p.longitude_deg).meters);
    TerrainStream optional(copy.path);
    auto near=optional.layout().location({21.5*128.,18.5*128.});
    optional.focus(near,90);optional.drain();
    CHECK(optional.stats().faults==1&&optional.stats().resident==9);
    for(int i=0;i<10;++i){optional.focus(near,90);optional.drain();}
    CHECK(optional.stats().faults==1&&optional.resident({21,18}));
    test::throws<std::runtime_error>([&]{optional.focus(optional.layout().location({3072.,2560.}),0);});
    CHECK(optional.resident({21,18}));
    fs::resize_file(copy.path,80);
    test::throws<std::invalid_argument>([&]{TerrainStream truncated(copy.path);});
}
}
