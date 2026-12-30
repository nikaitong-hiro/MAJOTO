#include "Test.hpp"
#include "Physics/Lab.hpp"
#include "Assets/SceneIO.hpp"
#include <cmath>
#include <iostream>
using namespace ge;
using namespace physics;
namespace {
auto definition(){return assets::import_source(GE_SOURCE "/Content/ValleyBridge.ge").scene;}
}
TEST(lab,analytic_and_conservation){
    auto def=definition();
    std::cout<<report(def);
    for(auto mode:{Mode::realtime,Mode::precision}){
        auto m=measure(def,mode);
        CHECK(m.max_drop_error<=1.e-8 && m.max_length_error<=1.e-6);
        CHECK(m.anchor_error<=1.e-9 && m.max_stretch<=(mode==Mode::realtime?.05:.02));
        CHECK(m.events==1 && m.control_events==0 && m.time_error<=1.e-8 && m.impulse_error<=1.e-5);
        CHECK(m.water_error<=1.e-9 && m.min_depth>=0);
    }
}
TEST(lab,conservative_switch){
    Lab lab(definition());
    auto& s=lab.state();
    lab.pause(false);for(int i=0;i<60;++i) lab.advance();
    CHECK(!lab.change(Mode::precision));lab.pause(true);
    auto swap=[&](Mode mode){
        auto before=lab.state();
        auto a=before.pool.totals();
        CHECK(lab.change(mode));
        CHECK(s.tick==before.tick && s.events==before.events && s.rigid.rock_id==before.rigid.rock_id);
        CHECK(s.rigid.rock.p==before.rigid.rock.p && s.rigid.broken==before.rigid.broken);
        auto b=s.pool.totals();
        CHECK(std::abs(a.h-b.h)<1.e-9 && std::abs(a.q-b.q)<1.e-9);
        CHECK(s.pool.cells.size()==Lab::resolution(mode));
    };
    swap(Mode::precision);
    lab.pause(false);for(int i=0;i<24;++i) lab.advance();lab.pause(true);
    CHECK(s.tick==84 && s.events==1 && s.rigid.broken);
    swap(Mode::realtime);
    auto start=s;
    for(int i=0;i<100;++i){swap(Mode::precision);swap(Mode::realtime);}
    auto diff=math::length(start.rigid.rock.p-s.rigid.rock.p);
    CHECK(start.pool.cells==s.pool.cells && diff<1.e-9 && s.tick==84 && s.events==1);
    std::cout<<"100 round trips; displacement_m="<<diff<<" volume_drift="<<s.pool.totals().h-start.pool.totals().h
             <<" momentum_drift="<<s.pool.totals().q-start.pool.totals().q<<'\n';
}
TEST(lab,rollback){
    Lab lab(definition());lab.pause(false);
    for(int i=0;i<78;++i) lab.advance();
    lab.pause(true);
    auto original=lab.state();
    for(auto f:{Fault::memory,Fault::version,Fault::unsupported}){
        CHECK(!lab.change(Mode::precision,f));
        lab.advance();
        auto& s=lab.state();
        CHECK(s.mode==Mode::realtime && s.tick==original.tick && s.pool.cells==original.pool.cells);
        CHECK(s.rigid.rock.p==original.rigid.rock.p && s.rigid.broken && s.events==1);
    }
    lab.pause(false);lab.advance();CHECK(lab.state().tick==79);
}
