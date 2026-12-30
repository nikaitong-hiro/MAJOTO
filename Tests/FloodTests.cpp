#include "World/Flood.hpp"
#include "Test.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <cstring>
using namespace ge;
using namespace ge::world;
using physics::Mode;
namespace {
auto sample(){return assets::import_source(GE_SOURCE "/Content/ValleyBridge.ge");}
}
TEST(flood,partitions_and_impulse){
    for(bool diverted:{false,true}){
        Flood f(sample(),diverted);
        CHECK(f.frame().total()==1920 && f.traversable() && !f.advance());
        f.pause(false);
        while(f.advance()){
            auto b=f.check();
            if(!b.valid()) std::cerr<<"Budget "<<b.relative_water<<" "<<b.zone<<" "<<b.mud<<" "<<b.momentum<<" "<<b.coupling<<"\n";
            CHECK(b.valid() && f.frame().minimum>=0);
        }
        auto& s=f.state();
        std::cout<<"divert="<<diverted<<" breach="<<s.breach<<" arrival="<<s.arrival<<" break="<<s.fracture
                 <<" peak="<<s.max_depth<<" area="<<s.max_area<<" bypass="<<f.frame().bypass<<" scour="<<f.frame().scour
                 <<" impulse="<<s.bridge_impulse<<" mud="<<s.balance.removed<<"/"<<s.balance.settled<<" reaction="<<s.drag_x<<"\n";
        CHECK(s.breach>30 && s.arrival>240 && s.fracture>s.arrival);
        CHECK(!f.traversable() && s.road && s.events==1 && f.alarms()==1 && s.debris.size()==16);
        CHECK(s.balance.seam>0 && s.balance.removed>0 && s.balance.settled>0 && s.drag_x>0);
    }
}
TEST(flood,mixed_handoff){
    Flood f(sample());
    f.pause(false);
    for(int i=0;i<240;++i) f.advance();
    CHECK(!f.state().arrival && !f.change(Mode::precision));
    f.pause(true);
    auto original=f.save();
    for(auto fault:{physics::Fault::unsupported,physics::Fault::version,physics::Fault::memory}){
        CHECK(!f.change(Mode::precision,fault) && f.save()==original);
    }
    auto migrate=[&](Mode target){
        auto before=f.state();unsigned alarms=f.alarms();
        CHECK(f.change(target) && f.state()==before && f.alarms()==alarms && f.paused());
        CHECK(f.check().valid() && f.transfer().volume<=1.e-8 && f.transfer().momentum<=1.e-8 && f.transfer().terrain<=1.e-8);
    };
    migrate(Mode::precision);f.pause(false);
    while(f.advance() && (!f.state().fracture || f.state().tick<f.state().fracture+12)) CHECK(f.check().valid());
    f.pause(true);CHECK(f.state().fracture && f.alarms()==1);
    auto copy=f.save();Flood g(sample());g.restore(copy);
    CHECK(g.save()==copy && g.mode()==Mode::precision && !g.alarms());
    migrate(Mode::realtime);
    auto bytes=f.save();
    auto columns=f.grid().cells();
    for(int i=0;i<100;++i){migrate(Mode::precision);migrate(Mode::realtime);}
    double worst=0;
    for(unsigned j=0;j<columns.size();++j){
        auto& a=columns[j];auto& b=f.grid().cells()[j];
        worst=std::max({worst,std::abs(a.h-b.h),std::abs(a.qx-b.qx),std::abs(a.qz-b.qz),std::abs(a.bed-b.bed),std::abs(a.s-b.s)});
    }
    if(bytes!=f.save()){
        auto changed=f.save();
        std::cout<<"First changed byte="<<std::mismatch(bytes.begin(),bytes.end(),changed.begin()).first-bytes.begin()<<" max per-field drift="<<worst<<"\n";
    }
    CHECK(worst<=1e-8);
    CHECK(f.save()==bytes);
    std::cout<<"Flood 100 post-fracture round trips / unchanged coarse snapshot / debris="<<f.state().debris.size()<<"\n";
    f.pause(false);while(f.advance()) CHECK(f.alarms()==1 && !f.traversable() && f.check().valid());
    CHECK(f.state().tick==Flood::duration);
}
TEST(flood,restore_around_fracture){
    auto package=sample();
    Flood a(package);
    a.pause(false);
    for(int i=0;i<543;++i) a.advance();
    CHECK(!a.alarms() && !a.state().fracture);
    Flood b(package);
    b.restore(a.save());b.pause(false);
    a.advance();b.advance();
    CHECK(a.state().fracture==544 && a.alarms()==1 && b.alarms()==1 && a.save()==b.save());
    auto event=b.save();
    b.restore(event);b.pause(false);
    while(a.advance()){CHECK(b.advance());CHECK(!b.alarms() && b.state().events==1);}
    CHECK(a.save()==b.save() && b.state().road);
    auto expected=b.save();
    auto invalid=[&](std::size_t offset,auto value){
        auto copy=event;
        std::memcpy(copy.data()+offset,&value,sizeof(value));
        unsigned sum=2166136261u;
        for(auto byte:std::span(copy).first(copy.size()-4)) sum=(sum^std::to_integer<unsigned>(byte))*16777619u;
        std::memcpy(copy.data()+copy.size()-4,&sum,4);
        test::throws<std::exception>([&]{b.restore(copy);});CHECK(b.save()==expected);
    };
    invalid(0,0u);invalid(40,0u);invalid(84,-1.);
    test::throws<std::invalid_argument>([&]{b.restore(std::span(event).first(30));});
    CHECK(b.save()==expected);
}
TEST(flood,persistence_and_custom_nodes){
    auto p=sample();p.flow.node(2).next=6;
    Flood f(p,true);f.pause(false);
    for(int i=0;i<690;++i) f.advance();
    CHECK(f.alarms()==1 && !f.state().road && !f.traversable());
    auto bytes=f.save();
    Flood g(p);g.restore(bytes);
    CHECK(g.paused() && !g.alarms() && g.state().diverted && g.save()==bytes);
    g.pause(false);f.advance();g.advance();CHECK(f.save()==g.save() && !g.alarms());
    Flood other(sample());auto unchanged=other.save();
    test::throws<std::invalid_argument>([&]{other.restore(bytes);});
    CHECK(other.save()==unchanged);
    bytes[71]^=std::byte{1};auto before=g.save();
    test::throws<std::invalid_argument>([&]{g.restore(bytes);});
    CHECK(g.save()==before);
}
TEST(flood,scheduled_resume){
    Flood live(sample(),true);live.schedule();live.pause(false);
    for(int i=0;i<240;++i) live.advance();
    CHECK(live.scheduled() && live.mode()==Mode::precision);
    auto switched=live.save();Flood resumed(sample());resumed.restore(switched);
    CHECK(resumed.scheduled() && resumed.mode()==Mode::precision && resumed.paused());
    CHECK(resumed.revision()!=live.revision());
    resumed.pause(false);
    while(live.advance()){
        CHECK(resumed.advance() && resumed.mode()==live.mode());
        CHECK(resumed.check().valid());
    }
    CHECK(resumed.state().fracture>240 && resumed.mode()==Mode::realtime && resumed.save()==live.save());
    CHECK(resumed.alarms()==1 && resumed.state().events==1 && resumed.state().debris.size()==16);
    CHECK(resumed.change(Mode::precision) && !resumed.scheduled());
}
TEST(flood,scheduled_failure_can_resume){
    Flood f(sample());f.schedule();f.pause(false);
    for(int i=0;i<239;++i) f.advance();
    CHECK(f.advance(true,physics::Fault::memory));
    CHECK(f.paused() && !f.scheduled() && f.mode()==Mode::realtime && f.state().tick==240);
    Flood loaded(sample());loaded.restore(f.save());
    CHECK(loaded.state()==f.state() && loaded.mode()==Mode::realtime && !loaded.scheduled());
    loaded.pause(false);CHECK(loaded.advance() && loaded.state().tick==241);
}
