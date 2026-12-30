#include "World/Isotopes.hpp"
#include "Core/Diagnostics.hpp"
#include "Platform/Platform.hpp"
#include "Renderer/Viewport.hpp"
#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
using namespace ge;
using world::Bench;
using Lab=world::IsotopeLab;
using physics::Mode;
namespace fs=std::filesystem;
namespace {
std::uint64_t number(std::string_view arg,std::uint64_t high=Lab::limit){
    std::uint64_t value{};
    const auto result=std::from_chars(arg.data(),arg.data()+arg.size(),value);
    if(result.ec!=std::errc{} || result.ptr!=arg.data()+arg.size() || value>high)
        throw std::invalid_argument("invalid isotope integer");
    return value;
}
void run(Lab& lab,std::uint64_t steps){
    if(steps>Lab::limit-lab.state().clock) throw std::invalid_argument("world time out of range");
    lab.pause(false);lab.advance(steps);lab.pause(true);
}
}
namespace {
void report(){
    std::cout<<"run,tick,seconds,shield,online,cooling,parent,daughter,stable,activity,signal,afterheat,power,thermal_store,delayed_store,supplied,generated,rejected,residual,sample_A,sample_B,sample_C\n";
    std::cout<<std::setprecision(14);
    for(auto mode:{Mode::realtime,Mode::precision})for(unsigned scenario=0;scenario<4;++scenario){
        Lab lab(mode);
        auto config=lab.state().settings;
        config.shield=scenario==1;
        lab.setup(config);
        for(unsigned t=0;t<=32*Lab::hz;t+=12){
            if(t) run(lab,12);
            if(t==8*Lab::hz){
                if(scenario==2)config.online=false;
                if(scenario==3)config.cooling=false;
                lab.setup(config);
            }
            const auto& s=lab.state();auto out=lab.output();auto counts=lab.counts();
            const auto& e=s.energy;
            std::cout<<(mode==Mode::realtime?"realtime":"precision")<<scenario<<','<<t<<','<<lab.seconds()<<','
                     <<config.shield<<','<<config.online<<','<<config.cooling<<','
                     <<s.material.parent<<','<<s.material.daughter<<','<<s.material.stable<<','
                     <<out.activity<<','<<out.signal<<','<<out.afterheat<<','<<out.power<<','
                     <<e.heat<<','<<e.delayed<<','<<e.supplied<<','<<e.generated<<','<<e.rejected<<','
                     <<world::nuc::balance(e)<<','<<counts.parent<<','<<counts.daughter<<','<<counts.stable<<'\n';
        }
    }
}
void status(const Lab& lab){
    auto& s=lab.state();auto out=lab.output();auto count=lab.counts();
    std::cout<<std::setprecision(12)<<"Isotopes tick="<<s.tick<<" clock="<<s.clock
             <<" events="<<s.events<<" alerts="<<lab.alerts()<<" mode="<<(s.mode==Mode::realtime?"realtime":"precision")
             <<" A="<<s.material.parent<<" B="<<s.material.daughter<<" C="<<s.material.stable
             <<" samples="<<count.parent<<'/'<<count.daughter<<'/'<<count.stable
             <<" signal="<<out.signal<<" power="<<out.power<<" afterheat="<<out.afterheat
             <<" generated="<<s.energy.generated<<" balance="<<world::nuc::balance(s.energy)<<'\n';
}
}
int isotope_main(int argc,char** argv){
    platform::enable_console_utf8();
    if(argc==2 && std::string_view(argv[1])=="--report"){report();return 0;}
    auto root=platform::executable_directory();
    fs::path save,capture,quick=root/"isotope-quick.iso";
    bool headless=false,loaded=false;
    Lab lab;Bench bench=Bench::detector;
    render::Frame f;
    for(int i=1;i<argc;++i){
        auto arg=std::string_view(argv[i]);
        auto value=[&]()->std::string_view{
            if(++i>=argc) throw std::invalid_argument("missing argument");
            return argv[i];
        };
        auto config=lab.state().settings;
        auto policy=lab.state().policy;
        if(arg=="--load" && i==1){lab.load_file(value());loaded=true;continue;}
        if(arg=="--seed" && i==1){lab=Lab(Mode::realtime,unsigned(number(value(),UINT32_MAX)));continue;}
        if(arg=="--ticks") run(lab,number(value()));
        else if(arg=="--offline-to") lab.catch_up(number(value()),true);
        else if(arg=="--remote-to") lab.catch_up(number(value()),false);
        else if(arg=="--freeze") policy.offline=false;
        else if(arg=="--evolve") policy.offline=true;
        else if(arg=="--precision")lab.change(Mode::precision);
        else if(arg=="--realtime")lab.change(Mode::realtime);
        else if(arg=="--shield")config.shield=true;
        else if(arg=="--unshield")config.shield=false;
        else if(arg=="--distance")config.distance=double(number(value(),12));
        else if(arg=="--stop")config.online=false;
        else if(arg=="--start")config.online=true;
        else if(arg=="--cooling-off")config.cooling=false;
        else if(arg=="--cooling-on")config.cooling=true;
        else if(arg=="--headless")headless=true;
        else if(arg=="--save")save=value();
        else if(arg=="--capture")capture=value();
        else if(arg=="--view"){
            auto name=value();
            if(name=="detector")bench=Bench::detector;
            else if(name=="plant")bench=Bench::generator;
            else if(name=="micro")bench=Bench::micro;
            else if(name=="fission")bench=Bench::fission;
            else if(name=="fusion")bench=Bench::fusion;
            else if(name=="transport")bench=Bench::transport;
            else throw std::invalid_argument("unknown experiment");
        }else if(arg=="--1440p"){f.width=2560;f.height=1440;}
        else if(arg=="--size"){
            auto pair=value();const auto sep=pair.find('x');
            if(sep==pair.npos) throw std::invalid_argument("expected WxH");
            f.width=unsigned(number(pair.substr(0,sep),4096));f.height=unsigned(number(pair.substr(sep+1),2160));
            if(f.width<320 || f.height<180)throw std::invalid_argument("frame too small");
        }else throw std::invalid_argument("MAJOTOLab --nuclear [--load file.iso | --seed n] [--precision] [--shield] [--distance 2..12] [--ticks n] [--stop] [--cooling-off] [--offline-to n] [--view detector|plant|micro|fission|fusion|transport] [--save file.iso] [--capture file.png | --headless] OR --nuclear --report");
        if(!lab.setup(config) || !lab.rules(policy)) throw std::invalid_argument("invalid experiment settings");
    }
    if(headless && !capture.empty()) throw std::invalid_argument("headless mode does not render");
    if(!capture.empty() && !save.empty() && fs::weakly_canonical(save)==fs::weakly_canonical(capture))
        throw std::invalid_argument("capture and save require different files");
    if(!save.empty())lab.save_file(save);
    status(lab);
    if(bench==Bench::fission||bench==Bench::fusion){
        const auto p=lab.reaction(bench);
        std::cout<<"reference_MeV="<<p.referenceMeV<<" reference_J="<<p.eventJ()
                 <<" animation_events="<<p.completed<<" remaining="<<p.remaining<<" products="<<p.products<<'\n';
    }else if(bench==Bench::transport){
        const auto p=lab.markers();
        std::cout<<"blocked="<<p.blocked<<" observed="<<p.observed<<" moving="<<p.moving<<" missed="<<p.missed<<'\n';
    }
    if(headless)return 0;
    auto package=assets::load_async(root/"Content/ValleyBridge.gpk").get();
    f.camera=render::isotope_camera(bench);
    f.capture=!capture.empty();f.vsync=!f.capture;
    platform::Window win(L"MAJOTO / Isotope Lab",f.width,f.height,!f.capture);
    auto device=rhi::create_d3d12(win.surface());
    render::Viewport viewport(*device,package);
    Stopwatch timer;
    double accum=0.;
    std::wstring note=loaded?L"已恢复":L"1 探测  2 发电  3 衰变  4 裂变  5 聚变  6 输运";
    while(win.poll()){
        const auto dt=std::min(.10,timer.seconds());timer.reset();
        const auto surface=win.surface();
        if(!surface.width || !surface.height){win.wait_for_event();timer.reset();continue;}
        f.width=surface.width;f.height=surface.height;
        const auto& input=win.input();
        const auto& key=input.pressed;
        f.camera.input(input,dt);
        for(int k=0;k<6;++k)if(key['1'+k]){
            bench=Bench(k);f.camera=render::isotope_camera(bench);
        }
        if(key['R'])f.camera=render::isotope_camera(bench);
        if(key[' '])lab.pause(!lab.paused());
        if(key[13]){lab=Lab(lab.state().mode,lab.state().seed);accum=0;note=L"已重置";}
        if(key[122])win.toggle_fullscreen();
        if(lab.paused()){
            auto config=lab.state().settings;
            if(key['B'])config.shield=!config.shield;
            if(key['P'])config.online=!config.online;
            if(key['C'])config.cooling=!config.cooling;
            if(key['Z'])config.distance=std::max(2.,config.distance-1.);
            if(key['X'])config.distance=std::min(12.,config.distance+1.);
            lab.setup(config);
            if(key['M']) lab.change(lab.state().mode==Mode::realtime?Mode::precision:Mode::realtime);
            if(key['N'] || key['T'])run(lab,std::min<std::uint64_t>(Lab::limit-lab.state().clock,key['T']?960:1));
            try{
                if(key[116]){lab.save_file(quick);note=L"已保存";}
                if(key[120]){lab.load_file(quick);accum=0;note=L"已读档";}
            }catch(const std::exception&){note=L"存读档失败，已保留当前状态";}
        }else{
            accum+=dt*Lab::hz;
            auto steps=std::min(std::uint64_t(accum),Lab::limit-lab.state().clock);
            if(steps){lab.advance(steps);accum-=steps;}
        }
        auto out=lab.output();auto& s=lab.state();auto& cfg=s.settings;
        std::wstring info;
        if(bench==Bench::detector)info=std::format(L"信号 {:.3f}/s  Z/X {:.0f} m  B 屏蔽{}",out.signal,cfg.distance,cfg.shield?L"开":L"关");
        else if(bench==Bench::generator)info=std::format(L"电力 {:.2f}  余热 {:.2f}  P 热源{}  C 冷却{}",out.power,out.afterheat,cfg.online?L"开":L"关",cfg.cooling?L"开":L"关");
        else if(bench==Bench::transport){
            auto p=lab.markers();info=std::format(L"游戏标记   通过 {}   遮挡 {}   飞行 {}   B 屏蔽",p.observed,p.blocked,p.moving);
        }else if(bench==Bench::fission||bench==Bench::fusion){
            auto p=lab.reaction(bench);
            info=std::format(L"{}  约 {:g} MeV  ·  模拟事件 {}",bench==Bench::fission?L"铀裂变平均":L"氢聚变净释放",p.referenceMeV,p.completed);
        }
        else {auto c=lab.counts();info=std::format(L"样本  A {}   B {}   C {}",c.parent,c.daughter,c.stable);}
        win.set_title(std::format(L"MAJOTO   /   核物理   {:.3f} s   {} · {}   |   {}   |   空格 播放/暂停   M 精度   T +8秒   |   {}",
            lab.seconds(),s.mode==Mode::realtime?L"实时":L"高精度",lab.paused()?L"暂停":L"运行",info,note));
        auto image=viewport.isotopes(lab,bench,f);
        if(f.capture){platform::write_png(capture,image.width,image.height,image.rgba);break;}
    }
    device->idle();device->verify();return 0;
}
