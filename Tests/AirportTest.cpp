#include "Editor/AirPanel.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <iostream>
#include <thread>
using namespace ge::airport;
#define CHECK(x) if(!(x))throw std::runtime_error("airport failure at "+std::to_string(__LINE__))
template<class F>static bool fails(F f){try{f();}catch(const std::exception&){return true;}return false;}
int main(int argc,char** argv)try{
    CHECK(argc==2);
    fs::path root=argv[1];
    fs::create_directories(root);
    Layout a;std::swap(a.objects[0],a.objects[3]);
    CHECK(source(a)==source(Layout{}));
    auto raw=source(a);
    auto from=raw.find("object"),to=raw.find("object",from+1);
    CHECK(decode(raw.substr(0,from)+raw.substr(to)+raw.substr(from,to-from))==Layout{});
    CHECK(fails([&]{decode(raw+"object 1");}));
    auto dup=raw;dup.replace(dup.find("3601"),4,"3602");
    CHECK(fails([&]{decode(dup);}));
    auto wrong=a;wrong.at(east).parent=radar;
    CHECK(fails([&]{cook(wrong);}));
    auto package=cook(a);
    for(size_t i=0;i<package.size();++i){
        auto bad=package;bad[i]^=std::byte{1};
        CHECK(fails([&]{unpack(bad);}));
        CHECK(fails([&]{unpack(std::span(package).first(i));}));
    }
    CHECK(unpack(package)==Layout{});
    std::cout<<"PASS stable identifiers, reordered source, bad references, duplicate IDs, all 116 truncations and 116 bit changes\n";
    Document doc;
    const auto project=ai::project_id(root/"east.mja");
    auto old=doc.layout();
    auto ticket=doc.ask(west,project);
    CHECK(!doc.receive(ticket,"SET 3602 10"));
    CHECK(!doc.receive(ticket,"SET 3601 101 POWER 1"));
    CHECK(!doc.receive(ticket,"SET 3601 35 POWER 2"));
    CHECK(!doc.receive(ticket,"SET 3601 35 POWER 0 SAVE"));
    CHECK(doc.receive(ticket,"SET 3601 35 POWER 0")&&!doc.accept(false));
    CHECK(doc.layout()==old&&!doc.canUndo()&&!doc.preview());
    CHECK(!doc.receive(ticket,"SET 3601 20"));
    ticket=doc.ask(west,project);
    CHECK(doc.receive(ticket,"SET 3601 35 POWER 0")&&doc.accept(true));
    CHECK(doc.layout().level(west)==0&&doc.layout().level(east)==0&&doc.layout().level(west,true)==35);
    CHECK(doc.undo()&&doc.layout()==old&&!doc.canUndo()&&doc.redo());
    ticket=doc.ask(east,project);CHECK(doc.undo());
    CHECK(!doc.receive(ticket,"SET 3602 5"));
    auto data=doc.layout();data.standard=60;doc.commit(data);
    CHECK(doc.layout().level(west)==60&&doc.layout().level(east)==95&&!doc.canRedo());
    ticket=doc.ask(east,project);CHECK(doc.receive(ticket,"SET 3602 10"));
    doc.open(old);CHECK(!doc.accept(true)&&doc.layout()==old);
    std::cout<<"PASS mixed device transaction, rejection has no history, one-step undo, redo invalidation, stale answer and stale preview\n";
    Panel ui(root/"probe.mja",true,true);
    auto& router=ui.router;
    const ai::Service one{"https://example.invalid/api","material"},two{"https://example.invalid/api","scene"};
    router.route(ai::Task::material,one);router.route(ai::Task::scene,two);
    int sends=0;
    const auto transport=[&](const auto& service,std::string_view content){
        ++sends;
        CHECK(service==one&&content.find("3601")!=content.npos&&content.find("1256")==content.npos);
        return ai::Result{"SET 3601 10 POWER 1",0.};
    };
    router.grant({project,one,{"Airport","setting"}});
    CHECK(fails([&]{ui.request(transport);})&&sends==0);
    const auto here=ai::project_id(ui.file);
    router.grant({here,one,{"Airport/3601","setting"}});
    CHECK(fails([&]{ui.request(transport);})&&sends==0);
    router.grant({here,one,{"Airport/3600","setting"}});
    ui.request(transport);ui.pending->reply.wait();ui.poll();
    CHECK(sends==1&&ui.doc.preview());ui.action(Tool::deny);
    ui.action(Tool::device);
    CHECK(fails([&]{ui.request(transport);})&&sends==1);
    router.grant({here,two,{"Airport/1256","setting"}});
    std::promise<void> permit;auto wait=permit.get_future();
    ui.request([&](const auto& service,std::string_view text){
        wait.wait();++sends;CHECK(service==two&&text.find("1256")!=text.npos);
        return ai::Result{"SET 1256 2",0.};
    });
    ui.action(Tool::disconnect);permit.set_value();ui.pending->reply.wait();ui.poll();
    CHECK(!ui.doc.preview()&&ui.doc.layout()==old&&sends==2);
    CHECK(fails([&]{ui.request(transport);}));
    std::cout<<"PASS offline transport only, task routing, wrong project, partial whitelist, revoke during request, discarded late reply\n";
    ui.action(Tool::rangeUp);ui.action(Tool::raise);ui.action(Tool::tiltDown);
    ui.action(Tool::save);ui.action(Tool::pack);
    auto saved=ui.doc.layout();CHECK(!ui.doc.dirty()&&read(ui.file,false)==saved&&read(ui.package,true)==saved);
    ge::platform::replace_file(ui.file,package);
    ui.action(Tool::load);CHECK(ui.doc.layout()==saved);
    ui.action(Tool::save);ui.update(500000000,100.);
    CHECK(!ui.meter.ticks());
    ui.action(Tool::play);ui.update(200000000,100.);
    CHECK(ui.meter.ticks()==9&&ui.clock.due()==15);
    ui.action(Tool::play);ui.action(Tool::switchPower);ui.update(400000000,100.);
    CHECK(ui.meter.ticks()==9&&ui.clock.due()==15);
    ui.action(Tool::advance);ui.update(0,100.);
    CHECK(ui.meter.ticks()==10&&ui.meter.curve.back().total==100.);
    ui.action(Tool::exportLog);CHECK(fs::file_size(root/"probe.timings.csv")>50);
    CHECK(!ui.doc.dirty()&&read(ui.package,true)==saved);
    std::cout<<"PASS package roundtrip, malformed load rollback, configuration preview while paused, meter step and performance log\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
