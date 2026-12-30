#include "Test.hpp"
#include "Animation/Rig.hpp"
#include "Assets/SceneIO.hpp"
#include "World/Valley.hpp"
#include "Renderer/Geometry.hpp"
#include <cmath>
#include <iostream>
using namespace ge;
using namespace animation;
TEST(animation,skeleton_keys_and_weights){
    auto& rig=Walker::rig();auto& j=rig.joints();
    CHECK(j.size()==15);
    Clip clip;clip.tracks.resize(j.size());
    auto turn=[](double angle){return Quaternion::axis_angle({0,1,0},angle);};
    clip.tracks[0]={{0,{{0,0,0},turn(3.)}},{.5,{{2,0,0},turn(-3.)}},{1,{{0,0,0},turn(3.)}}};
    auto p=clip.sample(j,.25);
    CHECK(p[0].offset.x==1 && p[0].rotation.rotate({1,0,0}).x<-.9999);
    CHECK(clip.sample(j,-.75)[0].offset==p[0].offset);
    clip.tracks[0][1].time=0;
    test::throws<std::invalid_argument>([&]{clip.sample(j,.2);});
    test::throws<std::invalid_argument>([]{Rig invalid({{"self",0,{}}});});
    std::array<Mat4,2> m{Mat4::identity(),Mat4::translation({0,2,0})};
    auto v=Rig::skin(m,{1,1,2},{0,0,1},{{0,1},{.2,.8}});
    CHECK(std::abs(v.position.y-2.6)<1e-12 && v.normal.z==1);
    test::throws<std::invalid_argument>([&]{Rig::skin(m,{},{},{{0,1},{.3,.4}});});
    test::throws<std::invalid_argument>([&]{Rig::skin(m,{},{},{{3},{1}});});
}
TEST(animation,planted_feet){
    Walker w;
    auto& rig=Walker::rig();
    double error=0;
    for(int k=0;k<=2048;++k){
        w.distance=(k-1024)*Walker::cycle/1024;
        w.weight=1;
        auto globals=rig.globals(w.pose());
        auto bottom=[&](unsigned i){return globals[i].point({0,-.1,0}).value();};
        auto l=bottom(footL),r=bottom(footR);
        error=std::max(error,std::abs(std::min(l.y,r.y)));
        CHECK(l.y>=-1.e-8 && r.y>=-1.e-8);
        auto index=k%1024;
        if(index<512) CHECK(std::abs(l.x+index*Walker::cycle/1024-.32)<1.e-8);
        else CHECK(std::abs(r.x+(index-512)*Walker::cycle/1024-.32)<1.e-8);
    }
    CHECK(error<1.e-8);
    std::cout<<"Stance error "<<error<<" m / 2049 samples\n";
}
TEST(animation,skin_rest_and_dynamics){
    auto data=render::ranger();
    auto& rig=Walker::rig();
    std::vector<Local> rest;for(auto& joint:rig.joints()) rest.push_back(joint.rest);
    auto palette=rig.palette(rest);auto g=data.deform({{},0,.1,1});
    CHECK(!g.indices.empty() && g.vertices.size()==data.weights.size());
    int mixed=0,moved=0;
    for(unsigned i=0;i<data.weights.size();++i){
        auto& v=data.rest.vertices[i];auto p=v.position;
        Vec3 bind{p[0],p[1],p[2]};
        auto a=Rig::skin(palette,bind,{0,1,0},data.weights[i]);
        CHECK(length(a.position-bind)<1e-8);
        auto q=g.vertices[i].position;
        auto n=g.vertices[i].normal;
        CHECK(std::abs(length({n[0],n[1],n[2]})-1)<1.e-5);
        moved+=length(Vec3{q[0],q[1],q[2]}-bind)>.01;
        mixed+=data.weights[i].weights[1]>0;
    }
    CHECK(moved>100 && mixed>100);
}
TEST(animation,handoff_pause_and_save){
    auto p=assets::import_source(GE_SOURCE "/Content/ValleyBridge.ge");
    world::Valley v(p.scene);
    v.move_player(6.1199,.8);
    auto a=v.player();
    CHECK(WorldPosition{}.moved(a.root).cell[0]==-1);
    v.move_player(.0002,.01);
    auto b=v.player();
    CHECK(WorldPosition{}.moved(b.root).cell[0]==0);
    CHECK(std::abs(b.root.x-a.root.x-.0002)<1.e-9);
    CHECK(std::abs(b.collider().lower.y-b.collider().radius-3.22)<1.e-9);
    auto before=v.save();
    v.leave();v.move_player(1,.5);v.enter();CHECK(v.save()==before);
    world::Valley restored(p.scene);restored.restore(before);
    CHECK(restored.save()==before);
    CHECK(restored.player().root==b.root && restored.player().distance==b.distance);
    v.advance(120);
    CHECK(v.route_closed());
    v.move_player(24,.8);
    CHECK(std::abs(v.player().root.x-1)>4.9);
}
