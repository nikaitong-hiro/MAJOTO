#include "Test.hpp"
#include "World/Isotopes.hpp"
#include "Renderer/Geometry.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace ge;
using namespace world;
using physics::Mode;
namespace {
void run(IsotopeLab& lab,std::uint64_t ticks){
    lab.pause(false);lab.advance(ticks);lab.pause(true);
}
std::string resummed(std::string text){
    text.erase(text.find('#'));
    unsigned v=2166136261u;
    for(unsigned char c:text) v=(v^c)*16777619u;
    return text+"#"+std::to_string(v);
}
}
TEST(isotopes,three_contexts){
    IsotopeLab a,b,c;
    a.pause(false);
    for(int i=0;i<960;++i)a.advance();
    a.pause(true);b.catch_up(960,true);c.catch_up(960,false);
    CHECK(a.state()==b.state() && c.state()==b.state() && a.alerts()==1 && !b.alerts() && !c.alerts());
    CHECK(a.state().events==1 && a.seconds()==8.);
    auto snap=b.save();b.catch_up(960,true);b.catch_up(45,false);CHECK(snap==b.save());
    auto p=b.state().policy;p.offline=false;CHECK(b.rules(p));
    b.catch_up(1920,true);CHECK(b.seconds()==8 && b.state().clock==1920);
    p.offline=true;CHECK(b.rules(p));b.catch_up(1920,true);CHECK(b.seconds()==8);
    p.require_player=true;CHECK(b.rules(p));b.catch_up(3000,true);b.catch_up(4000,false);CHECK(b.seconds()==8);
    run(b,120);CHECK(b.seconds()==9 && b.state().clock==4120);
    p.persistent=false;b.rules(p);a.restore(b.save());
    CHECK(!a.state().tick && a.state().clock==4120 && !a.state().events && a.state().material==nuc::Inventory{});
}
TEST(isotopes,energy_epochs){
    IsotopeLab lab;run(lab,960);
    auto warm=lab.output();auto prior=lab.state();
    for(int i=0;i<100;++i){CHECK(lab.change(Mode::precision));CHECK(lab.change(Mode::realtime));}
    CHECK(lab.state()==prior && warm.afterheat>0 && warm.power>0);
    auto next=prior.settings;next.online=false;
    CHECK(lab.setup(next));CHECK(lab.output()==warm);
    run(lab,360);
    CHECK(lab.output().power>0 && lab.output().power<warm.power && lab.output().afterheat<warm.afterheat);
    next.cooling=false;CHECK(lab.setup(next));CHECK(!lab.output().power);run(lab,47);
    IsotopeLab restored;restored.restore(lab.save());CHECK(restored.state()==lab.state() && !restored.alerts());
    lab.change(Mode::precision);restored.change(Mode::precision);
    lab.catch_up(2300,true);run(restored,2300-1367);
    CHECK(lab.state()==restored.state());
    CHECK(std::abs(nuc::balance(lab.state().energy))<1.e-9);
    CHECK(!lab.output().power && lab.state().energy.supplied==prior.energy.supplied);
}
TEST(isotopes,field_and_samples){
    IsotopeLab a,b(Mode::precision,2026);run(a,960);run(b,960);
    auto counts=a.counts();CHECK(counts.parent+counts.daughter+counts.stable==512);
    CHECK(a.sample(12).first!=b.sample(12).first && a.state().material==b.state().material);
    unsigned x=0,y=0,z=0;
    for(unsigned seed=0;seed<128;++seed){
        IsotopeLab trial(Mode::realtime,seed);
        run(trial,960);auto c=trial.counts();
        x+=c.parent;y+=c.daughter;z+=c.stable;
    }
    std::cout<<"Population n=65536 at 8s A/B/C "<<x<<'/'<<y<<'/'<<z<<'\n';
    CHECK(x+y+z==65536 && std::abs(double(x)-32768)<640 &&
        std::abs(double(y)-16384)<640 && std::abs(double(z)-16384)<640);
    auto settings=a.state().settings;settings.shield=true;
    auto direct=a.field(4,0),side=a.field(0,4);CHECK(direct==side && direct==a.output().signal);
    CHECK(a.setup(settings) && a.field(0,4)==side && a.field(4,0)==direct*.25 && !a.field(0,0));
    CHECK(a.field(4,0)==a.output().signal);
    CHECK(a.change(Mode::precision) && a.field(4,0)==a.output().signal);
    auto t=a.sample(12);auto bytes=a.save();b.restore(bytes);
    CHECK(b.save()==bytes && t.first==b.sample(12).first && t.second==b.sample(12).second);
    test::throws<std::out_of_range>([&]{a.sample(512);});
}
TEST(isotopes,invalid_and_terminal){
    IsotopeLab lab;lab.advance(240);CHECK(!lab.state().tick);
    lab.pause(false);CHECK(!lab.setup({}) && !lab.change(Mode::precision) && !lab.rules({}));
    test::throws<std::logic_error>([&]{lab.catch_up(480,true);});
    test::throws<std::invalid_argument>([&]{lab.advance(UINT64_MAX);});
    lab.pause(true);CHECK(!lab.setup({true,false,true,std::numeric_limits<double>::quiet_NaN()}));
    run(lab,960);auto before=lab.save();auto bad=before;
    bad[3]='.';auto altered=before;altered[altered.find('#')-1]='0';
    auto impossible=before;impossible.replace(impossible.find("960"),3,"220");
    for(auto bytes:{bad,before.substr(0,30),resummed(altered),resummed(impossible),before+"9"}){
        test::throws<std::invalid_argument>([&]{lab.restore(bytes);});
        CHECK(before==lab.save() && lab.alerts()==1 && lab.paused());
    }
    lab.catch_up(lab.limit,true);auto terminal=lab.save();lab.pause(false);
    CHECK(lab.paused() && lab.counts().stable==lab.size && lab.output().activity==0);
    IsotopeLab loaded;loaded.restore(terminal);CHECK(loaded.state()==lab.state());
    test::throws<std::invalid_argument>([&]{loaded.catch_up(lab.limit+1,true);});
    CHECK(loaded.save()==terminal);
}
TEST(isotopes,geometry){
    IsotopeLab a;run(a,960);
    for(auto bench:{Bench::detector,Bench::generator,Bench::micro}){
        auto g=render::isotope_geometry(a,bench);
        CHECK(g.indices.size()>100 && g.indices.size()%3==0);
        for(auto i:g.indices) CHECK(i<g.vertices.size());
    }
}
