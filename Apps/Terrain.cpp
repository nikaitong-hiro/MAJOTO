#include "Renderer/TerrainView.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <format>
#include <iostream>
#include <numbers>
#include <string_view>
#include <windows.h>

using namespace ge;
using namespace ge::world::space;
namespace {
struct Start {double lat,lon,heading,pitch,lift;};
constexpr Start places[]{
    {37.7205,-119.667,63.,-14.,1710.},
    {37.72815,-119.5732,57.,-6.,105.},
    {37.74546,-119.5914,276.,9.,0.}
};
int number(std::string_view text,int minimum,int maximum){
    int n{};const auto end=text.data()+text.size();auto r=std::from_chars(text.data(),end,n);
    if(r.ec!=std::errc{}||r.ptr!=end||n<minimum||n>maximum)throw std::invalid_argument("invalid numerical argument");
    return n;
}
}
int main(int argc,char** argv)try{
    platform::enable_console_utf8();
    auto root=platform::executable_directory();
    auto save=root/"Yosemite.walk";
    render::TerrainView view;view.width=1600;view.height=900;
    std::filesystem::path capture;
    bool debug=false,tour=false,load=false;
    unsigned samples=4;
    int place=0,ticks=0,bench=0;
    for(int i=1;i<argc;++i){
        auto value=[&](){if(++i>=argc)throw std::invalid_argument("missing argument");return argv[i];};
        std::string_view arg=argv[i];
        if(arg=="--capture")capture=value();
        else if(arg=="--site")place=number(value(),1,3)-1;
        else if(arg=="--samples")samples=number(value(),1,4);
        else if(arg=="--bench")bench=number(value(),180,7200);
        else if(arg=="--walk")ticks=number(value(),0,120000);
        else if(arg=="--1440p"){view.width=2560;view.height=1440;}
        else if(arg=="--debug")debug=true;
        else if(arg=="--clean")view.hud=false;
        else if(arg=="--tour-check")tour=true;
        else if(arg=="--load")load=true;
        else throw std::invalid_argument("MAJOTOTerrain [--site 1..3] [--walk ticks] [--bench frames] [--1440p] [--samples 1|2|4] [--capture new.png] [--clean] [--debug] [--tour-check] [--load]");
    }
    if(!capture.empty()&&(tour||capture.extension()!=".png"||std::filesystem::exists(capture)))
        throw std::invalid_argument("capture requires a new .png path");
    if(bench&&(tour||!capture.empty()||load||ticks))throw std::invalid_argument("use --bench separately");
    TerrainStream map(root/"Content/Terrain/Yosemite.mjt");
    auto ground=[&](double lat,double lon){return map.ground(lat,lon);};
    auto spawn=[&](int id){
        const auto& s=places[id];
        map.focus({s.lat,s.lon,0},s.heading);view.lift=s.lift;
        return SurfaceWalk(ground,{s.lat,s.lon,0},s.heading,s.pitch);
    };
    auto walk=spawn(place);
    if(load){walk.load_file(save);view.lift=0.;}
    if(ticks){view.lift=0.;walk.advance({1,0,false},ticks);}
    view.capture=!capture.empty()||tour;
    platform::Window window(L"MAJOTO   /   Yosemite",view.width,view.height,!view.capture&&!bench);
    auto gpu=rhi::create_d3d12(window.surface(),{debug,{},rhi::DepthOrder::reversed,samples});
    std::cout<<"samples="<<gpu->stats().samples<<" requested="<<samples<<'\n';
    render::TerrainViewRenderer renderer(map,*gpu);
    auto render=[&](){
        view.walker=walk.state();
        return renderer.draw(view);
    };
    if(bench){
        using Clock=std::chrono::steady_clock;
        walk=SurfaceWalk(ground,map.layout().location({1535.65,1544.5}),90.,4.);
        view.lift=0.;view.vsync=false;
        render();map.drain();gpu->idle();
        auto index=[&]{
            const auto p=walk.state().feet;
            return map.layout().tile(map.layout().grid(p.latitude_deg,p.longitude_deg).value());
        };
        auto last=index();std::vector<double> times;double boundary_ms=0.;
        auto start=Clock::now();
        for(int i=0;i<bench;++i){
            auto before=Clock::now();window.poll();
            walk.advance({1,0,false},2);render();
            const auto ms=std::chrono::duration<double,std::milli>(Clock::now()-before).count();
            times.push_back(ms);
            if(last!=index()){last=index();boundary_ms=std::max(boundary_ms,ms);}
        }
        gpu->idle();
        auto seconds=std::chrono::duration<double>(Clock::now()-start).count();
        gpu->verify();
        std::ranges::sort(times);
        if(!boundary_ms||map.stats().resident>12)throw std::runtime_error("benchmark missed boundary");
        std::cout<<std::format("Terrain adapter={} {}x{} frames={} tick={} throughput={:.2f} p50_ms={:.4f} p99_ms={:.4f} max_ms={:.4f} crossing_ms={:.4f} used={}\n",
            gpu->stats().adapter,view.width,view.height,bench,walk.state().tick,bench/seconds,times[times.size()/2],
            times[(times.size()*99-1)/100],times.back(),boundary_ms,map.stats().used);
        return 0;
    }
    if(tour){
        std::vector<std::uint64_t> checks;
        auto snapshot=[&]{
            window.poll();auto image=render();
            if(image.rgba.size()!=std::size_t(view.width)*view.height*4)throw std::runtime_error("invalid capture");
            std::uint64_t hash=0;
            for(auto b:image.rgba)hash=hash*131+b;
            checks.push_back(hash);
        };
        for(int i=0;i<3;++i){walk=spawn(i);snapshot();}
        view.lift=0.;view.hud=false;
        walk=SurfaceWalk(ground,map.layout().location({1535.65,1544.5}),90.,4.);
        snapshot();auto before=walk.save();walk.advance({1,0,false},240);snapshot();
        auto after=walk.state();walk=spawn(0);snapshot();walk.restore(before);
        view.lift=0.;walk.advance({1,0,false},240);snapshot();
        if(!(walk.state()==after)||checks[4]!=checks[6]||checks[3]==checks[4]||
            checks[0]==checks[1]||checks[1]==checks[2]||map.stats().used<3)
            throw std::runtime_error("terrain tour mismatch");
        gpu->idle();gpu->verify();
        std::cout<<"PASS terrain D3D12: 3 sites and seam traversal replay, resident="<<map.stats().resident
                 <<" used="<<map.stats().used<<" frames="<<checks.size()<<'\n';return 0;
    }
    using Clock=std::chrono::steady_clock;
    auto then=Clock::now();double debt=0.,messageTime=0.;
    std::wstring note;bool jump=false;
    while(window.poll()){
        auto now=Clock::now();double dt=std::min(.1,std::chrono::duration<double>(now-then).count());then=now;
        auto size=window.surface();
        if(!size.width||!size.height||(!view.capture&&!window.input().focused)){
            jump=false;window.wait_for_event();then=Clock::now();continue;
        }
        if(size.width!=view.width||size.height!=view.height){
            gpu->resize(size.width,size.height);view.width=size.width;view.height=size.height;
        }
        if(!view.capture){
            auto& in=window.input();auto& k=in.pressed;auto& held=in.held;
            if(k[VK_F11])window.toggle_fullscreen();
            if(k['H'])view.hud=!view.hud;
            for(int i=0;i<3;++i)if(k['1'+i]){
                walk=spawn(i);debt=0.;jump=false;messageTime=0.;
            }
            if(k[VK_F5]||k[VK_F9]){
                try{
                    if(k[VK_F5]){walk.save_file(save);note=L"已保存地表位置";}
                    else{walk.load_file(save);view.lift=0;note=L"已恢复地表位置";debt=0.;jump=false;}
                }catch(const std::exception&){note=L"存读失败，原存档已保留";}
                messageTime=3.;
            }
            if(in.dragging||in.secondary)walk.look(in.dx*.18,-in.dy*.16);
            if(in.wheel){
                view.lift=std::clamp((view.lift+6.)*std::exp(-.0019*in.wheel)-6.,0.,4200.);
                if(view.lift<.5)view.lift=0.;
            }
            const double f=double(held['W'])-held['S'],r=double(held['D'])-held['A'];
            if(view.lift>0){
                jump=false;debt=0.;
                if(f||r){
                    auto here=walk.state();auto rad=here.heading_deg*std::numbers::pi/180.;
                    const auto dist=dt*std::clamp(view.lift*.4,12.,650.)/std::hypot(f,r);
                    SurfaceFrame frame(here.feet);
                    auto next=from_ecef(frame.to_ecef({(f*std::sin(rad)+r*std::cos(rad))*dist,0.,
                        (-f*std::cos(rad)+r*std::sin(rad))*dist}));
                    if(map.layout().grid(next.latitude_deg,next.longitude_deg)){
                        next.height_m=0.;walk=SurfaceWalk(ground,next,here.heading_deg,here.pitch_deg);
                    }
                }
            }else{
                jump|=k[VK_SPACE];debt+=dt*SurfaceWalk::hz;
                while(debt>=1.){
                    walk.advance({f,r,jump||held[VK_SPACE]});jump=false;debt-=1.;
                }
            }
            messageTime-=dt;
            window.set_title(messageTime>0?L"MAJOTO   /   "+note:L"MAJOTO   /   优胜美地谷    1–3 观测点    滚轮升降    WASD 移动    按住鼠标转向    F11 全屏");
        }
        auto frame=render();
        if(view.capture){
            platform::write_png(capture,frame.width,frame.height,frame.rgba);
            auto& state=walk.state();
            std::cout<<std::format("Terrain ticks={} elevation={:.3f} lat={:.8f} lon={:.8f} lift={:.2f} resident={} reads={}\n",
                state.tick,state.feet.height_m,state.feet.latitude_deg,state.feet.longitude_deg,view.lift,map.stats().resident,map.stats().reads);
            break;
        }
    }
    gpu->idle();gpu->verify();return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
