#include "Test.hpp"
#include "Editor/Document.hpp"
#include "Platform/Platform.hpp"
#include <cstring>
using namespace ge;
using namespace ge::logic;
namespace {
auto sample(){return assets::import_source(GE_SOURCE "/Content/ValleyBridge.ge");}
}
TEST(logic,conditional_controls){
    auto graph=Graph::bridge();
    auto normal=Program(graph).run({14000,8500,true});
    CHECK(normal.close && normal.alarm && normal.trace==std::vector<unsigned>({1,2,3,4,5,6}));
    CHECK(normal.variables[0]==14000);
    auto remote=Program(graph).run({14000,8500,false});
    CHECK(remote.close && !remote.alarm && remote.trace.back()==5);
    graph.node(3).value=15000;
    graph.nodes.push_back({7,Op::constant,0,0,1,39,30,72});
    graph.connect(3,true,7);
    auto alternative=Program(graph).run({14000,8500,true});
    CHECK(!alternative.close && !alternative.alarm && alternative.variables[1]==39);
    graph.node(2).op=Op::limit;
    CHECK(Program(graph).run({14000,8500,true}).variables[0]==8500);
    graph.erase(7);CHECK(graph.node(3).otherwise==0);
}
TEST(logic,warning_wave){
    auto wav=ge::platform::alarm_wave();
    CHECK(wav.size()==26444 && std::memcmp(wav.data(),"RIFF",4)==0 && std::memcmp(wav.data()+8,"WAVE",4)==0);
    int peak=0;
    for(size_t i=44;i<wav.size();i+=2){
        std::int16_t sample{};std::memcpy(&sample,&wav[i],2);
        peak=std::max(peak,std::abs(int(sample)));
    }
    CHECK(peak>1000 && peak<10000);
}
TEST(logic,bad_connections){
    auto graph=Graph::bridge();
    for(unsigned target:{1u,2u,6u,42u}){
        test::throws<std::invalid_argument>([&]{graph.connect(6,false,target);});
        CHECK(graph.node(6).next==0);
    }
    test::throws<std::invalid_argument>([&]{graph.connect(4,true,6);});
    test::throws<std::invalid_argument>([&]{graph.erase(1);});
    graph.node(2).slot=100;
    test::throws<std::invalid_argument>([&]{Program check(graph);});
}
TEST(logic,edited_graph_runtime_save){
    auto p=sample();
    auto graph=p.flow;
    graph.connect(5,false,0);
    editor::Document doc(p);
    doc.change_flow(graph);doc.undo();CHECK(!doc.dirty());
    doc.redo();doc.play_pause();doc.update(1.);
    CHECK(doc.runtime()->route_closed() && !doc.runtime()->alerts());
    auto bin=assets::unpack(cook(doc.package()));
    CHECK(bin.flow==graph && assets::parse(serialize(bin)).flow==graph);
    doc.reset();
    graph.node(3).value=99999;
    doc.change_flow(graph);doc.play_pause();doc.update(1);
    auto& v=*doc.runtime();
    CHECK(v.damaged() && !v.route_closed() && !v.traversable() && !v.alerts());
    CHECK(v.execution().trace.size()==3);
    world::Valley restored(p.scene,graph.policy,graph);
    restored.restore(v.save());
    CHECK(restored.execution().trace.empty() && restored.execution().variables==v.execution().variables);
    CHECK(!restored.traversable() && !restored.route_closed());
    restored.advance(300);CHECK(!restored.alerts());
}
TEST(logic,offline_policy_cook){
    auto p=sample();
    p.flow.policy={false,true,true,false};
    auto bin=assets::unpack(cook(p));
    world::Valley world(bin.scene,bin.flow.policy,bin.flow);
    world.leave();world.advance(120);CHECK(!world.damaged());
    world.advance(120,true);CHECK(world.damaged() && world.route_closed() && !world.alerts());
    CHECK(world.execution().trace.back()==5);
}
