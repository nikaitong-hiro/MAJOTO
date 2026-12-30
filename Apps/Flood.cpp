#include "FloodReport.hpp"
#include "Core/Diagnostics.hpp"
#include "Renderer/Viewport.hpp"
#include "Platform/Platform.hpp"
#include <charconv>
#include <format>
#include <string_view>

using namespace ge;
namespace {
unsigned natural(std::string_view input){
    unsigned value{};
    auto r=std::from_chars(input.data(),input.data()+input.size(),value);
    if(r.ec!=std::errc{} || r.ptr!=input.data()+input.size()) throw std::invalid_argument("expected a nonnegative integer");
    return value;
}
render::Camera camera(unsigned view){
    switch(view){
    case 0: return {{30.,2.,0.},.49,.68,56.,.72};
    case 1: return {{16.,3.4,0.},1.06,.37,24.5,.74};
    case 2: return {{44.,1.72,0.},.88,.31,21.,.74};
    case 3: return {{32.,1.3,0.},0,1.44,66.,.65};
    default: throw std::invalid_argument("view must be 0, 1, 2 or 3");
    }
}
}
int main(int argc,char** argv) try{
    using physics::Mode;
    using world::Flood;
    platform::enable_console_utf8();
    auto root=platform::executable_directory();
    auto project=root/"Content/ValleyBridge.gpk",quick=root/"dam.save";
    std::filesystem::path capture,load,save,trace;
    bool cut=false,precision=false,mixed=false,report=false;
    bool hasDisplayOptions=false;
    unsigned count=0,angle=0;
    render::Frame frame;
    for(int i=1;i<argc;++i){
        std::string_view arg=argv[i];
        if(arg!="--report" && arg!="--trace" && arg!="--project") hasDisplayOptions=true;
        auto value=[&]()->std::string_view{
            if(++i>=argc) throw std::invalid_argument("missing argument");
            return argv[i];
        };
        if(arg=="--divert") cut=true;
        else if(arg=="--precision") precision=true;
        else if(arg=="--mixed") mixed=true;
        else if(arg=="--ticks") count=natural(value());
        else if(arg=="--project") project=value();
        else if(arg=="--capture") capture=value();
        else if(arg=="--save") save=value();
        else if(arg=="--load") load=value();
        else if(arg=="--view") angle=natural(value());
        else if(arg=="--report") report=true;
        else if(arg=="--trace") trace=value();
        else if(arg=="--1440p"){frame.width=2560;frame.height=1440;}
        else if(arg=="--size"){
            auto size=value();auto x=size.find('x');
            if(x==size.npos) throw std::invalid_argument("expected WIDTHxHEIGHT");
            frame.width=natural(size.substr(0,x));frame.height=natural(size.substr(x+1));
            if(frame.width<320 || frame.width>4096 || frame.height<180 || frame.height>2160) throw std::invalid_argument("invalid size");
        }else if(arg=="--no-water") frame.water=false;
        else throw std::invalid_argument("MAJOTOFlood [--project file.gpk] [--divert] [--precision | --mixed] [--view 0..3] [--capture frame.png --ticks 0..1440 --1440p] [--save path | --load path] [--report --trace samples.csv]");
    }
    if((mixed && precision) || (!load.empty() && (mixed || precision || cut)) || (!trace.empty() && !report))
        throw std::invalid_argument("conflicting run modes");
    auto package=assets::load_async(project).get();
    if(report){
        if(hasDisplayOptions)
            throw std::invalid_argument("report includes all six trials; use only --project and --trace");
        app::flood_report(package,trace);return 0;
    }
    frame.camera=camera(angle);
    Flood f(package,cut,precision?Mode::precision:Mode::realtime);
    app::Schedule schedule;
    if(mixed) f.schedule();
    if(!load.empty()) f.load_file(load);
    std::wstring note;
    if(count>Flood::duration-f.state().tick) throw std::invalid_argument("requested steps exceed 12 s");
    auto step=[&](){
        const auto automatic=f.scheduled();
        auto previous=f.mode();
        if(f.advance() && previous!=f.mode()) schedule.record(f);
        if(automatic && !f.scheduled()) note=L"自动切换失败，已暂停并保留原模式";
    };
    f.pause(false);
    for(unsigned i=0;i<count;++i){
        step();
        if(f.paused() && f.state().tick<Flood::duration) throw std::runtime_error("automatic mode change failed");
    }
    f.pause(true);
    if(!save.empty()) f.save_file(save);
    frame.capture=!capture.empty();frame.vsync=!frame.capture;
    frame.light=render::Frame::Light(package.light);
    platform::Window win(L"MAJOTO / Dam Break",frame.width,frame.height,!frame.capture);
    auto device=rhi::create_d3d12(win.surface());
    render::Viewport viewport(*device,package);
    Stopwatch timer;
    double accum=0.;
    auto restart=[&](bool branch){
        const bool restartScheduled=f.scheduled();
        f=Flood(package,branch,restartScheduled?Mode::realtime:f.mode());
        if(restartScheduled) f.schedule();
        accum=0;schedule={};note=L"已重置";
    };
    while(win.poll()){
        auto dt=std::min(.10,timer.seconds());timer.reset();
        auto surface=win.surface();
        if(!surface.width || !surface.height){win.wait_for_event();timer.reset();continue;}
        frame.width=surface.width;frame.height=surface.height;
        auto& k=win.input();
        frame.camera.input(k,dt);
        if(k.pressed['R']) frame.camera=camera(angle);
        for(unsigned i=0;i<=3;++i) if(k.pressed['1'+i]) frame.camera=camera(i);
        if(k.pressed['H']) frame.shadows=!frame.shadows;
        if(k.pressed['B']) frame.light=render::Frame::Light((int(frame.light)+1)%3);
        if(k.pressed[122]) win.toggle_fullscreen();
        if(k.pressed['T']){
            if(f.paused()) restart(!f.state().diverted);
            else note=L"请暂停后切换侧渠";
        }
        if(k.pressed[13]) restart(f.state().diverted);
        try{
            if(k.pressed[116]){f.save_file(quick);note=L"已保存";}
            if(k.pressed[120]){f.load_file(quick);schedule={};accum=0;note=f.scheduled()?L"已恢复自动切换":L"已恢复";}
        }catch(const std::exception&){note=L"存读档失败，原状态保留";}
        if(k.pressed[' ']){
            if(f.state().tick==Flood::duration) restart(f.state().diverted);
            f.pause(!f.paused());note.clear();
        }
        if(k.pressed['M']){
            if(!f.paused()) note=L"请先暂停";
            else if(f.change(f.mode()==Mode::precision?Mode::realtime:Mode::precision)){
                note=L"已手动切换精度";
            }else note=L"切换失败，原状态保留";
        }
        auto alarms=f.alarms();
        if(k.pressed['N'] && f.paused()){f.pause(false);step();f.pause(true);}
        if(!f.paused()){
            accum+=dt;
            while(accum>=1./Flood::hz && !f.paused()){step();accum-=1./Flood::hz;}
        }
        if(!frame.capture && f.alarms()>alarms) platform::signal_alarm();
        auto& s=f.state();auto& m=f.frame();
        win.set_title(std::format(L"MAJOTO   /   溃坝   {}   {}   {}   {:.2f} s   |   桥前 {:.2f} m   损伤 {:.0f}%   {}   |   空格 播放   M 暂停切换   T 改道   1-4 机位   F5 / F9   {}",
            s.diverted?L"已开挖":L"未开挖",f.mode()==Mode::precision?L"高精度":L"实时",f.paused()?L"暂停":L"运行",
            s.tick/120.,m.depth,f.damage()*100,s.road?L"已封路":s.fracture?L"桥面断裂":L"通行",note));
        auto image=viewport.flood(f,frame);
        if(frame.capture){
            platform::write_png(capture,image.width,image.height,image.rgba);
            std::cout<<"DamBreak "<<image.width<<"x"<<image.height<<" tick="<<s.tick<<" diverted="<<s.diverted
                <<" mode="<<(f.mode()==Mode::precision?"precision":"realtime")<<" breach="<<s.breach<<" arrival="<<s.arrival
                <<" fracture="<<s.fracture<<" fragments="<<s.debris.size()<<" road="<<s.road<<" events="<<s.events<<" alarms="<<f.alarms()
                <<" volume="<<m.total()<<" peak_depth="<<s.max_depth<<" force_peak="<<s.max_force<<" switches="<<schedule.changes
                <<" automatic="<<f.scheduled()<<'\n';
            break;
        }
    }
    device->idle();device->verify();return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
