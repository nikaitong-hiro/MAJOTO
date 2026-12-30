#include "Renderer/Viewport.hpp"
#include "Core/Diagnostics.hpp"
#include "Platform/Platform.hpp"
#include <iostream>
#include <cmath>
using namespace ge;
using namespace math;
namespace {
unsigned changed(const rhi::Image& a,const rhi::Image& b){
    GE_REQUIRE(a.width==b.width && a.height==b.height);
    unsigned n=0;
    for(size_t i=0;i<a.rgba.size();i+=4){
        int d=0;
        for(unsigned j=0;j<3;++j) d+=std::abs(int(a.rgba[i+j])-int(b.rgba[i+j]));
        n+=d>24;
    }
    return n;
}
bool aligns(const rhi::Image& img,Vec3 corner,const render::Camera& cam){
    Vec3 v=corner-cam.position();
    auto back=unit(cam.position()-cam.target).value(),right=unit(cross({0,1,0},back)).value();
    auto up=cross(back,right);
    auto scale=img.height*.5/(tan(cam.fov*.5)*-dot(v,back));
    int x=int(img.width*.5+scale*dot(v,right)),y=int(img.height*.5-scale*dot(v,up));
    for(int j=y-2;j<=y+2;++j)for(int i=x-2;i<=x+2;++i){
        if(i<0 || j<0 || i>=int(img.width) || j>=int(img.height)) continue;
        auto k=4*(j*img.width+i);
        if(img.rgba[k]==46 && img.rgba[k+1]==255 && img.rgba[k+2]==227) return true;
    }
    return false;
}
}
int main() try {
    auto p=assets::load_async(platform::executable_directory()/"Content/ValleyBridge.gpk").get();
    platform::Window win(L"Valley verification",960,540,false);
    auto gpu=rhi::create_d3d12(win.surface(),{true,{}});
    render::Viewport view(*gpu,p);
    render::Frame f{};
    f.width=960;f.height=540;f.capture=true;f.vsync=false;
    auto shot=[&](const char* tag){
        std::cout<<"Frame "<<tag<<" | camera x="<<f.camera.position().x<<" | objects="<<p.scene.objects.size()<<std::endl;
        auto a=view.render(p.scene,f);
        gpu->verify();
        return a;
    };
    auto base=shot("01/default");
    const auto first=gpu->last_profile();
    GE_REQUIRE(first.serial && first.target_bytes>960u*540*4 && first.budget>0);
    GE_REQUIRE(first.timings.size()==6 && first.timings[1].pass=="Reflection" && first.timings[4].pass=="Water");
    double total_ms=0;
    for(auto& t:first.timings){GE_REQUIRE(std::isfinite(t.gpu_ms) && t.gpu_ms>=0);total_ms+=t.gpu_ms;}
    GE_REQUIRE(total_ms>0);
    f.light=render::Frame::Light::backlight;
    GE_REQUIRE(changed(base,shot("01b/backlight"))>20000);
    f.light=render::Frame::Light::wet;
    GE_REQUIRE(changed(base,shot("01c/wet"))>20000);
    f.light=render::Frame::Light::day;
    f.water=false;
    GE_REQUIRE(changed(base,shot("01d/no-water"))>1500 && gpu->last_profile().timings.size()==4);
    f.water=true;f.exposure=.35f;
    GE_REQUIRE(changed(base,shot("01e/exposure"))>50000);
    f.exposure=.88f;f.aa=false;
    GE_REQUIRE(changed(base,shot("01f/no-aa"))>1500);
    f.aa=true;
    auto original=f;
    f.preview=12;f.camera={{0,.96,0},.45,.29,4.7,.62};
    auto material=shot("01g/material");
    auto modified=p;
    for(auto& a:modified.assets) if(a.id==12) a.surface={.18,.98};
    view.update_materials(modified);
    GE_REQUIRE(changed(material,shot("01h/metal"))>3000);
    f.preview=99999;
    GE_REQUIRE(changed(material,shot("01i/missing"))>3000);
    view.update_materials(p);
    f=original;
    GE_REQUIRE(base.rgba==shot("01j/restored").rgba);
    f.shadows=false;
    auto shadowDiff=changed(base,shot("02/lighting-control"));
    GE_REQUIRE(shadowDiff>1500);
    f.shadows=true; f.collision=true;
    auto collision=shot("03/deck-bounds");
    GE_REQUIRE(changed(base,collision)>500);
    for(double x:{-7.,9.}) for(double y:{2.78,3.22}) for(double z:{-1.8,1.8})
        GE_REQUIRE(aligns(collision,{x,y,z},f.camera));
    f.collision=false;f.camera.yaw=0;f.camera.target.x=-.0001;
    auto west=shot("04/west");
    GE_REQUIRE(WorldPosition{}.moved(f.camera.position()).cell[0]==-1);
    f.camera.target.x=.0001;
    GE_REQUIRE(WorldPosition{}.moved(f.camera.position()).cell[0]==0);
    auto east=shot("05/east");
    auto diff=changed(west,east);
    GE_REQUIRE(diff<west.width*west.height/100);
    for(auto& o:p.scene.objects) if(o.kind==scene::Kind::boulder) o.transform.position.y+=2;
    GE_REQUIRE(changed(east,shot("06/moved-boulder"))>1000);
    gpu->idle();gpu->verify();
    std::cout<<"PASS deck corners=8/8, shadow pixels="<<shadowDiff<<", boundary changed pixels="<<diff<<"/"<<east.width*east.height<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
