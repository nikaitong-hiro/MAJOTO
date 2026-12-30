#include "Renderer/Viewport.hpp"
#include "Core/Diagnostics.hpp"
#include "Platform/Platform.hpp"
#include <iostream>
#include <format>
#include <algorithm>
using namespace ge;
int isotope_main(int argc,char** argv);
int main(int argc,char** argv) try{
    if(argc>1 && std::string_view(argv[1])=="--nuclear") return isotope_main(argc-1,argv+1);
    using physics::Mode;
    auto package=assets::load_async(platform::executable_directory()/"Content/ValleyBridge.gpk").get();
    Mode start=Mode::realtime;
    unsigned ticks=0;
    std::filesystem::path path;
    for(int i=1;i<argc;++i){
        std::string_view arg=argv[i];
        if(arg=="--report"){std::cout<<physics::report(package.scene);return 0;}
        if(arg=="--precision") start=Mode::precision;
        else if(arg=="--ticks" && i+1<argc) ticks=std::stoul(argv[++i]);
        else if(arg=="--capture" && i+1<argc) path=argv[++i];
        else throw std::invalid_argument("MAJOTOLab [--report] [--precision] [--capture image.png] [--ticks 0...240]");
    }
    if(ticks>240) throw std::invalid_argument("experiment lasts 240 ticks");
    physics::Lab lab(package.scene,start);
    auto& s=lab.state();
    lab.pause(false);for(unsigned i=0;i<ticks;++i) lab.advance();lab.pause(true);
    platform::Window win(L"MAJOTO / Physics Lab",1440,810,path.empty());
    auto device=rhi::create_d3d12(win.surface());
    render::Viewport viewport(*device,package);
    render::Frame frame;
    auto reset=[&](){frame.camera={{0,2.1,.2},.19,.32,15.45,.68};};
    reset();
    frame.capture=!path.empty();frame.vsync=!frame.capture;
    double accum=0;
    Stopwatch timer;
    while(win.poll()){
        auto dt=std::min(.1,timer.seconds());timer.reset();
        auto surface=win.surface();
        if(!surface.width || !surface.height){win.wait_for_event();timer.reset();continue;}
        frame.width=surface.width;frame.height=surface.height;
        auto& k=win.input();
        frame.camera.input(k,dt);
        if(k.pressed['R']) reset();
        if(k.pressed[' ']){
            if(s.tick>=240){lab=physics::Lab(package.scene,s.mode);accum=0;}
            lab.pause(!lab.paused());
        }
        if(k.pressed[13]){lab=physics::Lab(package.scene,s.mode);accum=0;}
        if(k.pressed['M'] && lab.paused()) lab.change(s.mode==Mode::realtime?Mode::precision:Mode::realtime);
        if(k.pressed['N'] && lab.paused() && s.tick<240){lab.pause(false);lab.advance();lab.pause(true);}
        if(!lab.paused()){
            accum+=dt*120;
            while(accum>=1 && s.tick<240){lab.advance();accum-=1;}
            if(s.tick==240) lab.pause(true);
        }
        win.set_title(std::format(L"MAJOTO   /   物理实验室    |    {}    {}/240    {}    |    空格 播放/暂停    M 暂停切换    N 单步    Enter 重置    |    拉伸 {:.3f}%    水量 {:.5f} m³",
           s.mode==Mode::realtime?L"实时":L"高精度",s.tick,lab.paused()?L"暂停":L"运行",s.cloth.stretch()*100,s.pool.totals().h));
        auto image=viewport.lab(s,frame);
        if(frame.capture){
            platform::write_png(path,image.width,image.height,image.rgba);
            std::cout<<"PhysicsLab tick="<<s.tick<<" grid="<<s.pool.cells.size()<<" events="<<s.events<<'\n';
            break;
        }
    }
    device->idle();device->verify();
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
