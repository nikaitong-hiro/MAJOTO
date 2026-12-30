#include "Logic/Numerics.hpp"
#include "World/Flood.hpp"
#include "Test.hpp"
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace ge;
using namespace ge::num;
namespace {
template<class... T> auto feed(Graph& g,T... values){
    return g.commit(g.state().tick+1,std::array<Value,sizeof...(values)>{values...});
}
constexpr Unit velocity{1,0,-1};
}
TEST(numerics,clocks){
    for(int fps:{30,60,144}){
        Graph g(1,1./120.,{{"level",Op::input,metre},{"limit",Op::input,metre},{"wet",Op::duration,second,{0,1}}});
        for(int frame=1;frame<=5*fps;++frame){
            while(g.state().tick<uint64_t(frame*120/fps)){
                auto step=g.state().tick+1;
                CHECK(!feed(g,Value{step<=240||step>360?11.:9.,{1,0,0,0,.01}},Value{.10,metre}));
            }
        }
        CHECK(g.read(2).x==4&&g.read(2).stats.longest==240&&g.read(2).stats.run==240);
        CHECK(!feed(g,Value{.1,metre},Value{.1,metre})&&g.read(2).stats.total==481);
        auto saved=g.state();
        CHECK(g.commit(601,{}));CHECK(g.commit(603,{}));
        CHECK(feed(g,Value{1,mass},Value{.1,metre}).node=="level");
        CHECK(feed(g,Value{std::numeric_limits<double>::infinity(),metre},Value{.1,metre}));
        CHECK(g.state().tick==601&&g.read(2).stats==saved.cells[2].stats);
        saved.cells[2].stats.run=800;
        CHECK(g.restore(saved)&&g.state().tick==601);
    }
    Span strict;CHECK(strict.sample(1,.1,.1,false)&&!strict.total);
    Graph bad(1,.1,{{"a",Op::input,metre},{"b",Op::input,mass},{"add",Op::add,mass,{0,1}}});
    CHECK(bad.check().node=="add"&&bad.check().port=="1");
    Graph missing(1,.1,{{"rate",Op::derivative,velocity,{3}}});
    CHECK(missing.check().node=="rate");
}
TEST(numerics,systems){
    std::vector<Node> nodes;
    for(int i=0;i<6;++i)nodes.push_back({std::to_string(i),Op::input,i<4?scalar:metre});
    Node eq{"solve",Op::linear,metre,{0,1,2,3,4,5}};
    eq.rows=eq.inner=2;eq.cols=1;
    nodes.push_back(eq);
    Node y{"y",Op::component,metre,{6}};y.component=1;
    nodes.push_back(y);
    nodes.push_back({"x-y",Op::subtract,metre,{6,7}});
    eq.name="product";eq.op=Op::matmul;eq.in={0,1,2,3,6,7};
    nodes.push_back(eq);
    Graph g(1,.25,nodes);
    auto run=[&](double d){return feed(g,Value{1,scalar},Value{1,scalar},Value{1,scalar},Value{d,scalar},Value{5,metre},Value{1,metre});};
    CHECK(!run(-1)&&g.read(6).x==3&&g.read(7).x==2&&g.read(8).x==1&&g.read(6).error==0);
    CHECK(g.read(9).values.data==std::vector<double>({5.,1.}));
    auto problem=run(1);
    CHECK(problem.node=="solve"&&problem.reason.find("singular")!=std::string::npos&&g.state().tick==1&&g.read(7).x==2);
    CHECK(!run(-1));
}
TEST(numerics,integration){
    int calls=0;
    Node n{"position",Op::ode,metre,{0}};
    n.rate=[&](double,double,double speed){++calls;return speed;};
    Graph g(12,.25,{{"speed",Op::input,velocity},n,{"area",Op::integral,metre,{0}},
        {"slope",Op::derivative,velocity,{1}},{"average",Op::mean,metre,{1}},
        {"spread",Op::variance,{2},{1}},{"lookup",Op::curve,scalar,{1},{{0,1},{12,5}}}});
    for(int j=1;j<=12;++j)CHECK(!feed(g,Value{2,velocity}));
    CHECK(calls==12*12&&g.read(1).x==6&&g.read(2).x==6&&g.read(3).x==2);
    CHECK(g.read(4).x==3.25&&g.read(5).x>0&&g.read(6).x==3&&calls==144);
    auto saved=g.state();
    CHECK(!feed(g,Value{3,velocity})&&!g.restore(saved)&&g.read(1).x==6);
    auto rate=[](double,double x,double k){return x*k;};
    auto a=integrate(rate,0,1,1,1,1.,1),b=integrate(rate,0,.5,1,1,1.,1);
    CHECK(a&&b&&a.error>b.error&&std::abs(a.value.data[0]-std::exp(1.))>std::abs(b.value.data[0]-std::exp(.5)));
    n.rate=rate;n.limit=1;n.initial=1;n.tolerance=1.e-15;
    Graph reject(1,1.,{{"drive",Op::input,velocity},n});
    CHECK(!feed(reject,Value{0,velocity})&&feed(reject,Value{1,velocity}).node=="position");
    CHECK(reject.state().tick==1&&reject.read(1).x==1&&reject.read(0).x==0);
}
TEST(numerics,accounting){
    for(auto u:{mass,volume,joule}){
        std::array<Value,3> entries{{{-10,u},{8,u},{2,u}}};
        CHECK(budget(entries,{},Value{0,u}).closed);
        entries[2].x=3;
        CHECK(!budget(entries,{},Value{.1,u}).closed);
        CHECK(budget(entries,std::array{Value{2,u},Value{-1,u}},Value{0,u}).closed);
    }
    test::throws<std::invalid_argument>([]{budget(std::array{Value{1,volume}},{},{0,joule});});
    auto errors=compare(std::array{Sample{0,1},Sample{1,1},Sample{2,2}},std::array{Sample{0,0},Sample{2,2}},.5,.001);
    CHECK(errors.count==3&&errors.maximum==1&&errors.relativeCount==2&&errors.maxRelative==0&&errors.arrivalDelta==-1);
}
TEST(numerics,history_migration){
    auto project=assets::import_source(GE_SOURCE "/Content/ValleyBridge.ge");
    world::Flood f(project);f.pause(false);
    for(int i=0;i<544;++i)f.advance();
    auto file=f.save();
    auto seal=[](auto& bytes){
        unsigned hash=2166136261u;
        for(auto byte:std::span(bytes).first(bytes.size()-4))hash=(hash^std::to_integer<unsigned>(byte))*16777619u;
        std::memcpy(bytes.data()+bytes.size()-4,&hash,4);
    };
    auto bad=file;bad[bad.size()-64]^=std::byte{1};seal(bad);
    test::throws<std::exception>([&]{f.restore(bad);});CHECK(f.save()==file);
    bad=file;bad[bad.size()-52]^=std::byte{1};seal(bad);
    test::throws<std::exception>([&]{f.restore(bad);});CHECK(f.save()==file);
    file.resize(file.size()-60);file[3]=std::byte{'2'};seal(file);
    f.restore(file);CHECK(f.sample_start()==544&&!f.depth_time().tick&&!f.alarms()&&f.state().events==1);
    f.pause(false);CHECK(f.advance()&&f.depth_time().tick==1);
    auto migrated=f.save();f.restore(migrated);CHECK(f.save()==migrated&&!f.alarms());
}
TEST(numerics,river){
    auto project=assets::import_source(GE_SOURCE "/Content/ValleyBridge.ge");
    std::vector<Sample> runs[2];
    for(int mode=0;mode<2;++mode){
        std::vector<std::byte> final;
        for(unsigned resume:{0u,543u,544u}){
            world::Flood f(project,false,mode?physics::Mode::precision:physics::Mode::realtime);
            CHECK(!f.advance()&&!f.depth_time().tick);f.pause(false);
            unsigned alarms=0,total=0,run=0,longest=0,first=0;
            double peak=0;
            while(f.advance()){
                const auto t=f.state().tick;
                const auto d=f.frame().depth;
                if(!resume)runs[mode].push_back({t/120.,d});
                else CHECK(runs[mode].at(t-1).x==d);
                if(d>=.1){if(!first)first=t;++total;++run;}else run=0;
                longest=std::max(longest,run);peak=std::max(peak,d);
                const auto& s=f.depth_time();
                CHECK(s.tick==t&&s.first==first&&s.total==total&&s.run==run&&s.longest==longest&&s.peak==peak);
                if(resume==t){
                    alarms+=f.alarms();
                    auto file=f.save();f.restore(file);
                    CHECK(!f.advance()&&!f.alarms()&&f.save()==file);f.pause(false);
                }
            }
            CHECK(alarms+f.alarms()==1&&f.state().events==1);
            if(!resume)final=f.save();else CHECK(f.save()==final);
            std::cout<<"mode="<<mode<<" resume="<<resume<<" total="<<total<<" longest="<<longest<<" first="<<first<<" peak="<<peak<<" alarms=1\n";
        }
    }
    auto error=compare(runs[0],runs[1],.10,1e-6);
    CHECK(error.count==world::Flood::duration&&error.arrivalDelta&&std::isfinite(error.rms));
    std::cout<<"Realtime vs precision arrivalDelta="<<*error.arrivalDelta<<" peakDelta="<<error.peakDelta
        <<" RMS="<<error.rms<<" max="<<error.maximum<<" relative="<<error.maxRelative<<" n="<<error.relativeCount<<"\n";
}
