#include <WinSock2.h>
#include "Editor/Models.hpp"
#include "Test.hpp"
#include <fstream>
#include <iostream>
#include <thread>
#include <atomic>

using namespace ge;
using namespace ge::editor;
using namespace ge::editor::ai;
namespace {
auto data(){return assets::import_source(GE_SOURCE "/Content/ValleyBridge.ge");}
const std::string marker="WITHHELD_BRIDGE_NOTE";
struct Loopback {
    SOCKET listener=INVALID_SOCKET;
    std::jthread thread;
    std::atomic<unsigned> received=0,leaks=0;
    std::string base;
    Loopback(){
        WSADATA info;
        CHECK(!WSAStartup(MAKEWORD(2,2),&info));
        listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
        sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        CHECK(!bind(listener,reinterpret_cast<sockaddr*>(&addr),sizeof(addr)));
        int size=sizeof(addr);CHECK(!getsockname(listener,reinterpret_cast<sockaddr*>(&addr),&size));
        CHECK(!listen(listener,4));
        base="http://127.0.0.1:"+std::to_string(ntohs(addr.sin_port));
        thread=std::jthread([this](std::stop_token stop){
            while(!stop.stop_requested()){
                fd_set read{};FD_SET(listener,&read);
                timeval timeout{0,50000};
                if(select(0,&read,nullptr,nullptr,&timeout)<=0) continue;
                auto client=accept(listener,nullptr,nullptr);
                if(client==INVALID_SOCKET) return;
                ++received;
                DWORD limit=3000;
                setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&limit),sizeof(limit));
                std::string bytes;
                for(;;){
                    char buf[2048];
                    int n=recv(client,buf,sizeof(buf),0);
                    if(n<=0) break;
                    bytes.append(buf,n);
                    auto split=bytes.find("\r\n\r\n");
                    auto length=bytes.find("Content-Length: ");
                    if(split!=bytes.npos && length!=bytes.npos && bytes.size()>=split+4+strtoul(bytes.c_str()+length+16,nullptr,10)) break;
                }
                if(bytes.find(marker)!=bytes.npos || bytes.find("Authorization:")!=bytes.npos) ++leaks;
                bool redirect=bytes.starts_with("POST /redirect ");
                bool code=bytes.starts_with("POST /code ");
                std::string result=code?R"({"output":"LIMIT 18000"})":R"({"choices":[{"message":{"content":"REPLACE"}}]})";
                if(bytes.find(code?"\"input\"":"\"messages\"")==bytes.npos ||
                    bytes.find(code?"code-test":"scene-test")==bytes.npos) result="{}";
                std::string reply=redirect?"HTTP/1.1 307 Temporary Redirect\r\nLocation: "+base+"/other\r\n":"HTTP/1.1 200 OK\r\n";
                reply+="Connection: close\r\nContent-Type: application/json\r\nContent-Length: "+std::to_string(result.size())+"\r\n\r\n"+result;
                send(client,reply.data(),int(reply.size()),0);
                closesocket(client);
            }
        });
    }
    ~Loopback(){
        thread.request_stop();thread.join();closesocket(listener);WSACleanup();
    }
};
}
TEST(assistant,group_review){
    Document d(data());
    auto original=serialize(d.package());
    Review review(d,Proposal{2,true,18000});
    CHECK(review.open() && d.package().light==2 && !d.package().bridge_header);
    auto wet=serialize(d.package());
    test::throws<std::logic_error>([&]{review.approve();});
    auto preview=review.preview();
    CHECK(preview.cpp().find("bridgeLimitNs = 18000;")!=std::string::npos && preview.scene.get(200).asset==15001);
    CHECK(serialize(d.package())==wet);
    review.approve();
    CHECK(d.package().cpp()==preview.cpp() && d.selected().body.strength==18000 && !review.open());
    CHECK(serialize(assets::unpack(assets::cook(d.package())))==serialize(preview));
    d.play_pause();d.update(1);CHECK(!d.runtime()->damaged());d.reset();
    d.undo();CHECK(serialize(d.package())==wet);
    d.undo();CHECK(serialize(d.package())==original);
    d.redo();d.redo();CHECK(serialize(d.package())==serialize(preview));
    Review linked(d,Proposal{0,true,15500,.14,true});
    CHECK(d.package().light==2);
    linked.preview();linked.approve();
    CHECK(d.package().light==0 && d.package().asset(15001).surface.roughness==.14);
    d.undo();CHECK(serialize(d.package())==serialize(preview));
}
TEST(assistant,reject_stale_and_rollback){
    Document d(data());
    auto before=serialize(d.package());
    Review first(d,Proposal{{},true,17000});
    first.preview();first.reject();
    test::throws<std::logic_error>([&]{first.approve();});
    Review stale(d,Proposal{{},true,18000});
    stale.preview();
    auto flow=d.package().flow;flow.policy.offline=true;
    d.change_flow(flow);d.undo();
    CHECK(stale.stale());
    test::throws<std::logic_error>([&]{stale.approve();});
    Review invalid(d,Proposal{1,true,18000,7.5,true});
    test::throws<std::invalid_argument>([&]{invalid.preview();});
    CHECK(serialize(d.package())==before && !d.can_undo() && d.can_redo());
    Review another(d,Proposal{{},true,19000});
    Review other(d,Proposal{{},true,18000});
    another.preview();other.preview();other.approve();
    test::throws<std::logic_error>([&]{another.approve();});
    CHECK(d.selected().body.strength==18000);
}
TEST(assistant,deny_before_transport){
    Router router;
    Service target{"https://example.invalid/chat","foo"};
    router.route(Task::scene,target);
    router.grant({"A",target,{"Input","prompt"}});
    router.grant({"A",target,{"Scene","properties"}});
    auto sample=begin(Task::scene,"A","加固桥面",data());
    unsigned attempts=0,declines=0;
    Transport spy=[&](auto&,std::string_view input){++attempts;CHECK(input.find(marker)==input.npos);return Result{"REPLACE",.1};};
    auto denied=[&](auto input){
        auto count=attempts;
        test::throws<std::logic_error>([&]{router.send(input,spy,[&](auto&,auto& report){
            CHECK(!report.allowed());++declines;return false;
        });});
        CHECK(attempts==count);
    };
    router.send(sample,spy);CHECK(attempts==1);
    auto changed=sample;changed.project="B";denied(changed);
    router.route(Task::scene,{"https://other.invalid/chat","foo"});denied(sample);
    router.route(Task::scene,{target.url,"bar"});denied(sample);
    router.route(Task::scene,target);
    changed=sample;changed.parts[1].sources[0].path="ScenePrivate/Bridge";denied(changed);
    changed=sample;changed.parts[1].sources[0].type="notes";denied(changed);
    CHECK(declines==5);
    router.send(changed,spy,[](auto&,auto&){return true;});denied(changed);
    test::throws<std::logic_error>([&]{router.send(changed,spy,[&](auto&,auto&){router.revoke();return true;});});
    denied(sample);
    router.disconnect();
    test::throws<std::logic_error>([&]{router.send(sample,spy);});
    CHECK(attempts==2);
    std::cout<<"Policy PASS / denied="<<declines<<" / unauthorized transport calls=0\n";
}
TEST(assistant,loopback_and_handoff){
    Loopback server;
    Router router;
    Service sceneService{server.base+"/scene","scene-test"};
    Service codeService{server.base+"/code","code-test",Protocol::text};
    router.route(Task::scene,sceneService);router.route(Task::code,codeService);
    for(auto& service:{sceneService,codeService}){
        router.grant({"A",service,{"Input","prompt"}});
        router.grant({"A",service,{"Scene","properties"}});
    }
    auto scenario=data();
    scenario.scene.objects[1].name=marker;
    auto req=begin(Task::scene,"A","换成加固桥",scenario);
    auto response=router.send(req,http);
    auto proposal=decode(req.task,response.body);
    auto code=collaborate(req,proposal);
    test::throws<std::logic_error>([&]{router.send(code,http);});
    router.grant({"A",codeService,{"Code","cpp"}});
    router.grant({"A",codeService,{"Derived","summary"}});
    auto answer=router.send(code,http);
    proposal.threshold=decode(Task::code,answer.body).threshold;
    Document d(data());Review review(d,proposal);
    CHECK(review.preview().scene.get(200).body.strength==18000);
    review.approve();CHECK(server.received==2);
    for(std::string element:{"Body","History","Attachment","Summary","Retry"}){
        auto pending=code;
        std::vector<Part> original={{marker,{{"Private/Bridge","notes"}}}};
        pending.parts.push_back(Part::derive(marker,{"Derived/"+element,"summary"},original));
        test::throws<std::logic_error>([&]{router.send(pending,http);});
    }
    router.revoke();
    test::throws<std::logic_error>([&]{router.send(code,http);});
    CHECK(server.received==2 && !server.leaks);
    std::cout<<"Loopback only / scene-test "<<response.milliseconds<<" ms / code-test "<<answer.milliseconds
        <<" ms / requests="<<server.received<<" / denied body,history,attachment,summary,retry,revoked / marker leaks=0\n";
    sceneService.url=server.base+"/redirect";
    router.route(Task::scene,sceneService);
    test::throws<std::runtime_error>([&]{router.send(req,http,[](auto&,auto&){return true;});});
    CHECK(server.received==3 && !server.leaks);
}
TEST(assistant,configuration_and_limits){
    Router r;
    for(auto url:{"http://example.invalid/api","http://127.0.0.1:12@example.invalid/api","https://a.invalid/path?token=bad","https://user:pass@foo.invalid/v1"})
        test::throws<std::invalid_argument>([&]{r.route(Task::code,{url,"model"});});
    for(auto text:{"LIMIT 100001","LIMIT 1000 run","LIGHT 2","#include <foo>"})
        test::throws<std::invalid_argument>([&]{decode(Task::code,text);});
    CHECK(decode(Task::material,"ROUGHNESS 0.21").roughness==.21 && decode(Task::scene,"LIGHT 2").light==2u);
    auto id=project_id("local.ge");
    auto file="provider-fixture.cfg";
    {
        std::ofstream cfg(file);
        cfg<<"project \""<<id<<"\"\nroute scene chat http://127.0.0.1:7777/chat local -\n"
            "allow scene chat http://127.0.0.1:7777/chat local - Input prompt\n";
    }
    test::throws<std::invalid_argument>([&]{Router::load(file,"different.ge");});
    r=Router::load(file,"local.ge");std::filesystem::remove(file);
    auto ok=begin(Task::scene,id,"灯光",data());
    CHECK(r.inspect(ok).missing.size()==1);
    for(auto bad:{"Input/../Private","Input//Command","Input\\Hidden","C:/Project","Input.","/Input"}){
        auto req=ok;req.parts[0].sources[0].path=bad;
        test::throws<std::invalid_argument>([&]{r.inspect(req);});
    }
    ok.parts[0].body="Authorization: Bearer fake";
    test::throws<std::invalid_argument>([&]{r.inspect(ok);});
}
