#include "Test.hpp"
#include "Assets/SceneIO.hpp"
#include "World/Valley.hpp"
#include "Platform/Platform.hpp"
#include <cmath>
#include <algorithm>
#include <iostream>
using namespace ge;
using namespace ge::world;
namespace {
scene::Snapshot definition(){return assets::import_source(GE_SOURCE "/Content/ValleyBridge.ge").scene;}
void verify_ownership(Valley& v){
    auto owns=[&](int c){return std::ranges::count(v.cell(c).owners,v.state().rock_id);};
    CHECK(owns(v.owner())==1 && owns(1-v.owner())==0);
    CHECK(v.cell(0).revision==v.clock() && v.cell(1).revision==v.clock());
}
}
TEST(valley,impulse_and_sleep){
    auto p=definition();
    Valley high(p);
    high.advance(1200);
    auto& s=high.state();
    CHECK(s.broken && high.alerts()==1 && high.route_closed() && !high.traversable());
    CHECK(high.snapshot().objects.size()==p.objects.size()+12 && high.event().tick==72);
    CHECK(std::abs(s.peak_impulse-2200*1.12*std::sqrt(2*9.81*1.73))<1e-6);
    CHECK(s.rock.asleep());
    for(auto& b:s.boards) CHECK(b.asleep());
    for(auto& r:p.objects) if(r.id==200) r.body.strength=18000.;
    Valley low(p);
    low.advance(1200);
    CHECK(low.traversable() && !low.damaged() && !low.alerts() && low.snapshot().objects.size()==p.objects.size());
    CHECK(low.state().rock.asleep() && std::abs(low.state().rock.p.y-4.67)<1e-7);
    CHECK(low.state().peak_impulse==s.peak_impulse);
    std::cout<<"Impulse="<<s.peak_impulse<<" N s | fracture tick="<<high.event().tick<<" | low threshold=8500 | high threshold=18000\n";
}
TEST(valley,high_speed_and_exact_threshold){
    auto s=physics::initial(definition());
    s.rock.p={1,5,0};s.rock.v={0,-400,0};s.bridge.limit=1.e9;
    physics::RigidSolver solver;
    auto original=s;
    auto contact=solver.integrate(s,{});
    CHECK(contact.time>0 && contact.time<.001 && !s.broken);
    CHECK(s.rock.p.y>=4.67 && s.rock.v.y>0);
    CHECK(std::abs(contact.point.y-3.22)<1.e-7);
    original.bridge.limit=contact.impulse;
    CHECK(!solver.integrate(original,{}).fracture);
}
TEST(valley,clock_and_handoff){
    auto p=definition();
    Valley v(p);
    for(int tick=1;tick<=71;++tick){
        v.advance(1);verify_ownership(v);
        CHECK(v.owner()==(tick>=71) && !v.damaged());
    }
    CHECK(v.transfers()==1);
    CHECK(v.walk(-7,14)==7);
    auto before=v.save();
    v.advance(1);auto after=v.save();
    Valley replay(p);replay.restore(before);
    CHECK(replay.owner()==1 && replay.traversable());verify_ownership(replay);
    replay.advance(1);
    CHECK(replay.save()==after);
    Valley a(p),b(p);
    for(int i=0;i<30;++i) a.update(1./30);
    for(int i=0;i<144;++i) b.update(1./144);
    CHECK(a.save()==b.save() && a.step()==120);
}
TEST(valley,stream_and_reload){
    auto p=definition();
    Valley v(p);v.advance(94);
    auto after=v.save();
    v.leave();CHECK(v.snapshot().objects.empty() && !v.cell(0).collision_ready());
    v.preload();CHECK(v.cell(0).collision_ready() && !v.traversable() && v.snapshot().objects.empty());
    v.enter();verify_ownership(v);
    CHECK(v.damaged() && v.snapshot().objects.size()==p.objects.size()+12 && !v.traversable() && v.alerts()==1);
    Valley replay(p);replay.restore(after);
    CHECK(replay.save()==after && !replay.alerts() && replay.route_closed());
    CHECK(replay.walk(-7,14)<-4.9 && replay.walk(7,-14)>4.9);
    replay.advance(600);CHECK(!replay.alerts() && replay.event().tick==72 && replay.snapshot().objects.size()==p.objects.size()+12);
    auto file=std::filesystem::current_path()/"valley-test.save";
    replay.save_file(file);replay.save_file(file);
    Valley fresh(p);fresh.load_file(file);
    CHECK(fresh.save()==replay.save());std::filesystem::remove(file);
}
TEST(valley,event_rules){
    auto p=definition();
    Valley remote(p);remote.advance(20);remote.leave();remote.advance(100);remote.enter();
    CHECK(remote.damaged() && !remote.alerts() && remote.event().context==Context::remote);
    Valley paused(p,{false,false});paused.leave();paused.advance(120);paused.enter();
    CHECK(paused.traversable() && paused.step()==0 && paused.clock()==120);
    auto last=paused.save();
    paused.advance(100,true);CHECK(paused.save()==last);
    Valley offline(p,{false,true});offline.advance(12);offline.leave();offline.advance(120,true);
    CHECK(offline.damaged() && offline.event().context==Context::offline && !offline.alerts());
    Valley restored(p);restored.restore(offline.save());CHECK(!restored.traversable() && !restored.alerts());
    Valley require(p,{true,true,true,true});require.leave();require.advance(120,true);require.advance(120);
    require.enter();CHECK(!require.damaged() && require.step()==0);
    require.advance(120);CHECK(require.damaged() && require.alerts()==1);
    Valley transient(p,{true,true,false});transient.advance(120);
    CHECK(transient.damaged());restored.restore(transient.save());
    CHECK(restored.traversable() && !restored.step());
}
TEST(valley,transactional_restore_and_upgrade){
    Valley v(definition());v.load_file(GE_SOURCE "/Tests/Data/Legacy.save");
    CHECK(v.step()==120 && v.damaged() && !v.alerts());
    auto baseline=v.save();CHECK(baseline.starts_with("GE_SAVE 4"));
    for(auto bad:{std::string("GE_SAVE 99"),baseline.substr(0,baseline.size()-5),baseline+"trailing"}){
        test::throws<std::invalid_argument>([&]{v.restore(bad);});
        CHECK(v.save()==baseline);
    }
}
