#include "World/StepPolicy.hpp"
#include "World/WorldTime.hpp"
#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <cmath>
#include <string>
using Clock=ge::world::StepClock;
using Count=Clock::Count;
static void check(bool ok,int line){if(!ok)throw std::runtime_error("clock check "+std::to_string(line));}
#define REQUIRE(x) check(bool(x),__LINE__)
int main(int argc,char** argv)try{
    auto ok=[](Count){return true;};
    Clock c;
    std::vector<Count> events;
    auto record=[&](Count t){events.push_back(t);return true;};
    c.advance(200'000'000);
    REQUIRE(c.settle(9,record).count==9&&c.due()==15&&c.phase()==0);
    auto saved=c.snapshot();
    c.pause(true);c.advance(3*Clock::second);
    REQUIRE(c.settle(90,record).count==0&&c.due()==15);
    c.pause(false);
    REQUIRE(c.settle(4,record).count==4&&c.due()==11);
    auto fail=c.settle(4,[&](Count t){return t!=16&&record(t);});
    REQUIRE(fail.failed&&fail.count==2&&c.due()==9);
    while(c.due())REQUIRE(c.settle(4,record).count<=4);
    REQUIRE(events.size()==24);
    for(Count i=0;i<24;++i)REQUIRE(events[i]==i+1);
    std::cout<<"PASS 200 ms / 9 steps committed / 15 owed, bounded recovery, pause and retry with exact event sequence\n";
    Clock clean;clean.rate(800000);clean.advance(10*Clock::second);
    REQUIRE(clean.settle(960,ok).count==960&&!clean.due()&&clean.snapshot().target_ns==8*Clock::second);
    Clock old;REQUIRE(old.restore(saved));old.rate(800000);old.advance(10*Clock::second);
    REQUIRE(old.settle(960,ok).count==960&&old.due()==15);
    auto invalid=saved;invalid.committed=25;auto before=old.snapshot();
    REQUIRE(!old.restore(invalid)&&old.snapshot()==before);
    invalid=saved;invalid.version=2;REQUIRE(!old.restore(invalid)&&old.snapshot()==before);
    std::cout<<"PASS 0.8 x 10 s: 8 s target, clean debt=0, previous 15 steps preserved, invalid snapshot rejected\n";
    Clock fine,whole;
    fine.rate(333333);whole.rate(333333);
    for(int i=0;i<100000;++i)fine.advance(100001);
    whole.advance(100001ULL*100000);
    REQUIRE(fine.snapshot()==whole.snapshot()&&fine.phase()==whole.phase());
    auto original=whole.snapshot();
    try{whole.advance(UINT64_MAX);REQUIRE(false);}catch(const std::overflow_error&){}
    REQUIRE(whole.snapshot()==original);
    std::cout<<"PASS fractional carry and rollback on overflow\n";
    using namespace ge::world;
    Budget p;Governor g;
    for(int i=0;i<6;++i)g.observe(p,i,i+1,9,9);
    REQUIRE(g.ppm==900000);
    for(int i=0;i<40;++i)g.observe(p,3,2,9,9);
    REQUIRE(g.ppm==900000);
    for(int i=0;i<60;++i)g.observe(p,0,0,1,9);
    REQUIRE(g.ppm==1000000);
    RunMode mode;
    REQUIRE(!mode.select(Mode::reference,clean));clean.pause(true);
    REQUIRE(mode.select(Mode::reference,clean));
    Cursor cursor;REQUIRE(cursor.accept(1,true)&&!cursor.accept(1,false)&&!cursor.accept(3,false)&&cursor.valid(1));
    ge::logic::Policy rules{};rules.remote=true;rules.offline=false;rules.require_player=false;
    auto remote=time_window(2,9,rules,TimeSource::remote),offline=time_window(remote.cursor,32,rules,TimeSource::offline);
    REQUIRE(remote.elapsed==7&&offline.elapsed==0&&offline.cursor==32);
    std::cout<<"PASS bounded slow/recovery, pause-only switch, event cursor, remote/offline policy\n";
    using P=Precision;
    Quality q;Allocation a;Signal load;
    auto move=[](P,P){return true;};
    load.gpu=true;
    for(int i=0;i<6;++i)REQUIRE(a.update(q,load,move).empty()&&a.level==P::live);
    q.kind=Work::display;
    for(int i=0;i<4;++i)REQUIRE(a.update(q,load,move).empty());
    REQUIRE(a.level==P::approximate&&a.reason=="GPU");
    load.node=P::live;
    REQUIRE(!a.update(q,load,[](P,P){return false;}).empty()&&a.level==P::approximate);
    REQUIRE(a.update(q,load,move).empty()&&a.level==P::live);
    q.layers[2]=Limits{P::off,P::approximate};REQUIRE(!a.update(q,load,move).empty());
    q.layers[4]=Limits{P::live,P::reference,P::reference};q.supported=6;
    REQUIRE(!a.update(q,load,move).empty()&&a.level==P::live);
    q.supported=15;REQUIRE(a.update(q,load,move).empty()&&a.level==P::reference&&a.origin==4);
    REQUIRE(mode.value==Mode::reference);
    q.layers[4]=Limits{P::off,P::live,P::off};REQUIRE(!a.update(q,load,move).empty());
    load={};REQUIRE(a.update(q,load,move).empty()&&a.level==P::off&&mode.value==Mode::reference);
    std::cout<<"PASS local overrides, locks, node dependency, GPU vs CPU, rejected handoff, independent mode\n";
    for(int i=1;i<argc;++i){
        std::ifstream stream(argv[i]);
        std::string line;std::getline(stream,line);std::getline(stream,line);
        Clock replay;Count prior=0,worst=0,settledAt=0,frames=0;
        while(std::getline(stream,line)){
            std::istringstream row(line);std::string field;
            std::getline(row,field,',');REQUIRE(std::stoull(field)==frames++);
            std::getline(row,field,',');
            const Count now=Count(std::llround(std::stod(field)*1e6));
            REQUIRE(now>=prior);
            replay.advance(now-prior);prior=now;
            auto done=replay.settle(9,ok);REQUIRE(done.count<=9);
            worst=std::max(worst,replay.due());
            if(!settledAt&&worst&&!replay.due())settledAt=frames;
        }
        REQUIRE(frames>1000&&worst>0&&settledAt&&replay.due()==0&&replay.snapshot().committed==prior*120/Clock::second);
        std::cout<<"PASS "<<argv[i]<<" elapsedNs="<<prior<<" maxDebtTicks="<<worst<<" clearAfterFrames="<<settledAt<<" finalTicks="<<replay.snapshot().committed<<" debt=0\n";
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
