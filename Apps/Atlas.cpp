#include "Renderer/Globe.hpp"
#include "Core/Diagnostics.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <windows.h>

using namespace ge;
using namespace world::space;
namespace {
double number(std::string_view input,double low,double high){
    double x{};auto end=input.data()+input.size();auto status=std::from_chars(input.data(),end,x);
    if(status.ec!=std::errc{} || status.ptr!=end || !(x>=low && x<=high)) throw std::invalid_argument("invalid view parameter");
    return x;
}
std::wstring wide(const std::string& s){
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);
    std::wstring out(n,' ');if(n)MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),out.data(),n);
    return out;
}
constexpr std::wstring_view names[]={L"太阳",L"水星",L"金星",L"地球",L"火星",L"木星",L"土星",L"天王星",L"海王星",L"月球"};
}
int main(int argc,char** argv) try{
    platform::enable_console_utf8();
    const auto catalog=solar_system();
    EarthAtlas atlas(platform::executable_directory()/"Content");
    std::size_t city=atlas.city_index("Beijing");
    render::Survey view;
    std::filesystem::path image;
    const bool tour=argc==2 && std::string_view(argv[1])=="--tour-check";
    auto select=[&](BodyId id){
        view.body=id;view.latitude=id==3?27.:16.;view.longitude=id==3?104.:26.;
        view.altitude=catalog.at(id).radius_m*(id==6?5.3:2.35);
    };
    auto site=[&](std::size_t i){
        city=i;auto& record=atlas.cities()[city];
        view.body=3;view.latitude=record.location.latitude_deg;view.longitude=record.location.longitude_deg;
        view.altitude=315000.;view.clouds=false;view.roads=true;
    };
    for(int i=1;!tour && i<argc;++i){
        auto arg=std::string_view(argv[i]);
        auto value=[&]()->std::string_view{if(++i>=argc) throw std::invalid_argument("missing option value");return argv[i];};
        if(arg=="--body"){
            auto id=catalog.find(value());if(!id) throw std::invalid_argument("unknown body");
            select(*id);
        }else if(arg=="--city")site(atlas.city_index(value()));
        else if(arg=="--site"){
            double id=number(value(),0,double(atlas.cities().size()-1));
            if(std::trunc(id)!=id)throw std::invalid_argument("city index must be integral");
            site(std::size_t(id));
        }else if(arg=="--latitude")view.latitude=number(value(),-90,90);
        else if(arg=="--longitude")view.longitude=std::remainder(number(value(),-360,360),360.);
        else if(arg=="--altitude-km")view.altitude=1000.*number(value(),40,24.*catalog.at(view.body).radius_m/1000.);
        else if(arg=="--time")view.seconds=number(value(),0,6.3e9);
        else if(arg=="--sunlight")view.lights=true;
        else if(arg=="--grid")view.grid=true;
        else if(arg=="--clean")view.hud=false;
        else if(arg=="--clear")view.clouds=false;
        else if(arg=="--no-roads")view.roads=false;
        else if(arg=="--capture")image=value();
        else if(arg=="--1440p"){view.width=2560;view.height=1440;}
        else if(arg=="--list"){
            for(std::size_t n=0;n<catalog.size();++n){
                auto& b=catalog.at(n);
                std::cout<<n<<' '<<b.name<<" radius_m="<<std::setprecision(12)<<b.radius_m<<" orbit_m="<<b.orbit_radius_m<<'\n';
            }
            return 0;
        }else throw std::invalid_argument("MAJOTOAtlas [--body Earth|Moon|Mars|...] [--city Beijing | --site index] [--latitude deg] [--longitude deg] [--altitude-km km] [--clear] [--grid] [--time seconds] [--sunlight] [--no-roads] [--capture file.png] [--1440p]");
    }
    view.capture=!image.empty() || tour;
    platform::Window window(L"MAJOTO  /  Planet Atlas",view.width,view.height,!view.capture);
    auto device=rhi::create_d3d12(window.surface());
    render::Globe globe(atlas,catalog,*device);
    if(tour){
        auto snapshot=[&](unsigned w,unsigned h){
            window.resize(w,h);window.poll();view.width=w;view.height=h;
            auto frame=globe.draw(view);
            if(frame.width!=w || frame.height!=h || frame.rgba.size()!=std::size_t(w)*h*4)
                throw std::runtime_error("Atlas back buffer dimensions diverged");
            return std::move(frame.rgba);
        };
        site(city);auto initial=snapshot(1040,680);
        if(!globe.visible().sites || !globe.visible().segments)throw std::runtime_error("blank city layer");
        auto start=view;
        view.hud=false;view.roads=false;view.lights=true;
        std::vector<std::vector<std::uint8_t>> checks;
        for(std::size_t i=0;i<catalog.size();++i){
            select(i);view.seconds+=2800.;
            auto screen=snapshot(720,450);
            if(std::ranges::find(checks,screen)!=checks.end())throw std::runtime_error("duplicate planet");
            checks.push_back(std::move(screen));
        }
        select(3);
        for(double lat:{-90.,0.,90.}){
            view.latitude=lat;view.longitude=-180.;auto a=snapshot(800,512);
            view.longitude=180.;if(snapshot(800,512)!=a)throw std::runtime_error("seam mismatch");
        }
        view=start;
        if(snapshot(1040,680)!=initial)throw std::runtime_error("Atlas return changed reference");
        device->idle();device->verify();
        std::cout<<"PASS Atlas / 10 distinct targets / 3 sizes / poles and seam / identical return\n";
        return 0;
    }
    bool running=false;
    Stopwatch timer;
    std::wstring closest;
    double old_lat=200,old_lon=500;
    while(window.poll()){
        auto seconds=std::min(.10,timer.seconds());timer.reset();
        auto surface=window.surface();
        if(!surface.width || !surface.height){window.wait_for_event();timer.reset();continue;}
        view.width=surface.width;view.height=surface.height;
        const auto& input=window.input();auto& k=input.pressed;
        if(k['R']){view=render::Survey{};running=false;view.width=surface.width;view.height=surface.height;}
        if(k[122])window.toggle_fullscreen();
        for(unsigned n=0;n<10;++n)if(k['0'+n])select(n);
        if(k['G'])view.grid=!view.grid;
        if(k['H'])view.hud=!view.hud;
        if(k['C'])view.clouds=!view.clouds;
        if(k['L'])view.lights=!view.lights;
        if(k['V'])view.roads=!view.roads;
        if(k[' '])running=!running;
        if(k[9])site((city+atlas.cities().size()+(input.held[16]?-1:1))%atlas.cities().size());
        if(k['B'])site(atlas.city_index("Beijing"));
        if(k['F'])site(atlas.nearest({view.latitude,view.longitude,0}));
        const auto& body=catalog.at(view.body);
        if(running){
            const double dt=seconds*900;
            view.seconds+=dt;
            if(body.rotation_period_s!=0)view.longitude-=360.*dt/body.rotation_period_s;
        }
        view.altitude=std::clamp(view.altitude*std::exp(-.0014*input.wheel+seconds*1.6*(input.held['X']-input.held['Z'])),
            40000.,body.radius_m*24.);
        double speed=std::min(1.,view.altitude/body.radius_m);
        view.longitude+=speed*(seconds*63.*(input.held['D']-input.held['A'])-input.dx*90./view.height);
        view.latitude+=speed*(seconds*52.*(input.held['W']-input.held['S'])+input.dy*80./view.height);
        view.latitude=std::clamp(view.latitude,-90.,90.);view.longitude=std::remainder(view.longitude,360.);
        auto frame=globe.draw(view);
        auto vis=globe.visible();
        if(view.capture){
            platform::write_png(image,frame.width,frame.height,frame.rgba);
            auto pose=catalog.surface_position(view.body,catalog.surface(view.body,{view.latitude,view.longitude,0}),
                {0,view.altitude,0},view.seconds);
            auto range=math::length(pose.relative_to(catalog.center(view.body,view.seconds)));
            std::cout<<std::setprecision(12)<<"Atlas body="<<body.name<<" altitude_m="<<view.altitude
                <<" radius_to_eye_m="<<range<<" clock="<<view.seconds<<" roads="<<vis.lines<<" segments="<<vis.segments
                <<" cities="<<vis.sites<<" lat="<<view.latitude<<" lon="<<view.longitude;
            if(view.body==3){
                auto ground=atlas.sample(view.latitude,view.longitude);
                std::cout<<" sample_m="<<ground.meters<<" land="<<ground.land;
            }
            std::cout<<'\n';break;
        }
        if(view.latitude!=old_lat || view.longitude!=old_lon){
            old_lat=view.latitude;old_lon=view.longitude;
            closest=wide(atlas.cities()[atlas.nearest({old_lat,old_lon,0})].zh);
        }
        std::wstring layer=view.body!=3?L"程序化外观":std::format(L"附近聚落 {}   道路 {}   城市 {}",closest,vis.lines,vis.sites);
        window.set_title(std::format(L"MAJOTO   /   {}   高度 {:.1f} km    {:.3f}°, {:.3f}°   |   {}   |   0–9 天体   滚轮 缩放   B 北京   L 日照   空格 {}",
            names[view.body],view.altitude/1000.,view.latitude,view.longitude,layer,running?L"暂停":L"自转"));
    }
    device->idle();device->verify();return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
