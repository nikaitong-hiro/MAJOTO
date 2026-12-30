#include "Core/Diagnostics.hpp"
#include "Platform/Platform.hpp"
#include "RHI/Device.hpp"
#include "Renderer/Lens.hpp"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <future>
#include <string_view>
using namespace ge;
using namespace ge::rhi;
namespace ge::rhi {
void test_texture_retirement(Device&,Draw&);
void test_driver_error(bool);
}
namespace {
auto shader(const char* name){return platform::read_file(platform::executable_directory()/"Shaders"/name);}
template<typename F>
void expect_error(std::string_view expected,F fn){
    try { fn(); }
    catch(const std::exception& e){
        std::cout<<"[negative] "<<e.what()<<'\n';
        GE_REQUIRE(std::string_view(e.what()).find(expected)!=std::string_view::npos);
        return;
    }
    throw std::runtime_error("missing error");
}
}
static void check_samples(unsigned request) {
    platform::Window win(L"MAJOTO | coverage",507,319,false);
    auto device=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,request});
    auto& gpu=*device;
    const auto actual=gpu.stats().samples;
    GE_REQUIRE(actual<=request && (actual==1 || actual==2 || actual==4));
    auto triangle=[&](Pass pass){
        Draw tri{};
        tri.pipeline=gpu.pipeline(pass,shader("Bootstrap.vs.dxil"),shader("Bootstrap.ps.dxil"));
        return tri;
    };
    auto main=triangle(Pass::triangle),hdr=triangle(Pass::sky);
    Draw post{};
    post.pipeline=gpu.pipeline(Pass::post,shader("Post.vs.dxil"),shader("Post.ps.dxil"));
    post.params[43]=1;
    for(unsigned width:{507u,643u,2560u,512u}){
        unsigned height=width==2560?1440:319;
        auto center=((height/2)*width+width/2)*4;
        gpu.resize(width,height);
        auto render=[&](bool capture){
            gpu.begin({0,0,0,0});
            gpu.begin_range("coverage");
            gpu.draw(main);
            gpu.end_range();
            return gpu.end(capture,false);
        };
        auto img=render(true);
        GE_REQUIRE(img.width==width && img.height==height && gpu.last_profile().target_bytes>0);
        const auto basic=gpu.last_profile().target_bytes;
        GE_REQUIRE(img.rgba[3]==0 && img.rgba[center+3]==255);
        unsigned partial=0,quarter=0;
        for(size_t i=3;i<img.rgba.size();i+=4){
            auto a=img.rgba[i];
            if(!a || a==255)continue;
            ++partial;
            if(a==64 || a==191)++quarter;
            else GE_REQUIRE(a==128 || a==127);
        }
        GE_REQUIRE(actual==1?partial==0:partial>120);
        GE_REQUIRE(actual==4?quarter>60:quarter==0);
        gpu.begin({1,0,0,1});
        gpu.begin_range("HDR");
        gpu.begin_shadow();gpu.end_shadow();
        for(auto target:{Target::reflection,Target::scene}){
            gpu.begin_target(target);gpu.draw(hdr);gpu.end_target();
        }
        gpu.draw(post);
        gpu.end_range();
        auto result=gpu.end(true,false);
        GE_REQUIRE(result.rgba[0]==0 && result.rgba[center+1]>80);
        auto all=gpu.last_profile().target_bytes;
        GE_REQUIRE(all>basic+uint64_t(width)*height*actual*12);
        render(false);
        GE_REQUIRE(render(true).rgba==img.rgba);
        GE_REQUIRE(gpu.last_profile().target_bytes==all);
        std::cout<<"request="<<request<<" samples="<<actual<<" width="<<width
                 <<" partial="<<partial<<" quarter="<<quarter<<" main_bytes="<<basic<<" all_bytes="<<all<<'\n';
    }
    gpu.idle();gpu.verify();
}
static void check_portrait(unsigned samples){
    platform::Window win(L"MAJOTO | HDR resolve",507,319,false);
    auto d=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,samples});
    Draw chart{d->pipeline(Pass::sky,shader("ToonRamp.vs.dxil"),shader("Portrait.chart.dxil"))};
    Draw inspect{d->pipeline(Pass::post,shader("ToonRamp.vs.dxil"),shader("Portrait.inspect.dxil"))};
    for(unsigned w:{507u,633u}){
        d->resize(w,319);
        auto render=[&](Target target){
            d->begin({0,0,0,0});
            d->begin_target(target);
            if(target==Target::scene2x)
                expect_error("scene2x",[&]{d->draw(inspect);});
            d->draw(chart);
            d->end_target();
            d->begin_target(Target::reflection);
            d->end_target();
            d->draw(inspect);
            return d->end(true,false);
        };
        auto image=render(Target::scene2x);
        auto at=[&](unsigned x,unsigned y,unsigned c){return int(image.rgba.at((w*y+x)*4+c));};
        GE_REQUIRE(image.width==w && image.height==319);
        GE_REQUIRE(at(0,0,0)==255 && at(w-1,318,0)==0);
        GE_REQUIRE(std::abs(at(10,9,1)-191)<=1 && std::abs(at(9,9,1)-64)<=1);
        GE_REQUIRE(at(10,9,2)==0 && at(9,9,2)==255 && at(10,10,2)==255);
        auto native=render(Target::scene);
        GE_REQUIRE(std::abs(int(native.rgba[1])-128)<=1);
        GE_REQUIRE(render(Target::scene2x).rgba==image.rgba);
    }
    d->idle();d->verify();
    std::cout<<"PASS HDR 2x odd resize / border / radiance / focus / switches / samples="<<d->stats().samples<<"\n";
}
static void check_sample_lens(unsigned request,bool stable){
    platform::Window win(L"MAJOTO | Subpixel lines",507,319,false);
    auto d=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,request});
    const auto vs=shader("ToonRamp.vs.dxil");
    auto make=[&]{return d->pipeline(Pass::sample_composite,vs,shader(stable?"SampleLens.readStable.dxil":"SampleLens.readSamples.dxil"));};
    const auto stats=d->stats();
    if(!stats.sampleRead){
        expect_error("multisample",make);
        d->verify();
        std::cout<<"PASS unsupported sample reads rejected, samples="<<stats.samples<<"\n";
        return;
    }
    GE_REQUIRE(stats.samples>1);
    Draw combine{make()};
    Draw room{d->pipeline(Pass::sky,vs,shader("Portrait.room.dxil"))};
    Draw ink{d->pipeline(Pass::sky,vs,shader("SampleLens.pattern.dxil"))};
    Draw legacy{d->pipeline(Pass::composite,vs,shader("Portrait.lens.dxil"))};
    for(unsigned w:{507u,632u}){
        d->resize(w,319);
        auto take=[&](unsigned id){
            d->begin({0,0,0,0});
            expect_error("composite",[&]{d->draw(combine);});
            d->begin_target(Target::backdrop);d->draw(room);d->end_target();
            expect_error("composite",[&]{d->draw(combine);});
            ink.params[0]=float(id);ink.params[1]=float(w);
            legacy.params[0]=float(w);legacy.params[1]=319.f;legacy.params[2]=2.f;
            d->begin_target(Target::scene2x);d->draw(ink);d->end_target();
            d->draw(combine);d->draw(legacy);
            d->begin_target(Target::scene2x);d->draw(ink);d->end_target();
            d->draw(combine);
            return d->end(true,false);
        };
        int lo=255,hi=0;
        const auto first=take(0);
        for(unsigned id=0;id<stats.samples;++id){
            auto image=take(id);
            GE_REQUIRE(id!=0 || image.rgba==first.rgba);
            auto at=[&](unsigned x,unsigned c){return int(image.rgba.at((w*25+x)*4+c));};
            GE_REQUIRE(at(0,1)==255 && at(w-1,1)==255 && at(100,1)==0);
            if(stable)for(unsigned x=128;x<=384;++x)GE_REQUIRE(at(x,1)==0);
            int sum=0;
            for(unsigned x=97;x<=103;++x){
                GE_REQUIRE(std::abs(at(x,0)+at(x,2)-255)<=1);
                sum+=at(x,0);
            }
            GE_REQUIRE(std::abs(sum-127.5/stats.samples)<4.);
            lo=std::min(lo,at(99,0));hi=std::max(hi,at(99,0));
        }
        GE_REQUIRE(hi-lo>=3);
        std::cout<<"PASS subpixel line stable="<<stable<<" width="<<w<<" samples="<<stats.samples<<" range="<<lo<<".."<<hi<<"\n";
    }
    d->idle();d->verify();
}
static void check_lens(unsigned samples){
    render::Lens optics{1.2,.1,4.};
    const double r=optics.infinity_radius(900);
    GE_REQUIRE(std::abs(r-51.13636363636)<1.e-6);
    GE_REQUIRE(optics.infinity_radius(1800)==2.*r);
    optics.fNumber=8.;
    GE_REQUIRE(optics.infinity_radius(900)==.5*r);
    optics.fNumber=0.;
    expect_error("Invalid lens",[&]{(void)optics.infinity_radius(900);});
    platform::Window win(L"MAJOTO | Lens",507,319,false);
    auto d=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,samples});
    const auto vs=shader("ToonRamp.vs.dxil");
    Draw room{d->pipeline(Pass::sky,vs,shader("Portrait.room.dxil"))};
    Draw subject{d->pipeline(Pass::sky,vs,shader("Portrait.subject.dxil"))};
    Draw combine{d->pipeline(Pass::composite,vs,shader("Portrait.lens.dxil"))};
    for(unsigned w:{507u,632u}){
        d->resize(w,319);
        auto take=[&](bool refined,float radius){
            room.params[0]=radius;
            combine.params[0]=float(w);combine.params[1]=319.f;
            combine.params[2]=subject.params[0]=refined?2.f:1.f;
            d->begin({0,0,0,0});
            expect_error("composite",[&]{d->draw(combine);});
            d->begin_target(Target::backdrop);
            expect_error("composite",[&]{d->draw(combine);});
            d->draw(room);d->end_target();
            expect_error("composite",[&]{d->draw(combine);});
            d->begin_target(refined?Target::scene2x:Target::scene);
            d->draw(subject);d->end_target();
            d->begin_target(Target::reflection);d->end_target();
            d->draw(combine);
            return d->end(true,false);
        };
        auto wide=take(true,72.f);
        auto get=[&](const Image& pic,unsigned x,unsigned y,unsigned c){
            return int(pic.rgba.at((y*w+x)*4+c));
        };
        for(bool hi:{true,false}){
            auto pic=take(hi,72.f);
            GE_REQUIRE(get(pic,0,0,0)==255 && get(pic,w-1,318,2)==255);
            GE_REQUIRE(get(pic,96,45,0)>127 && get(pic,96,45,0)<250);
            GE_REQUIRE(get(pic,96,265,0)==255);
            GE_REQUIRE(get(pic,190,42,1)==255 && get(pic,190,42,2)==0);
            GE_REQUIRE(std::abs(get(pic,230,42,1)-128)<=1 && std::abs(get(pic,230,42,2)-128)<=1);
            for(unsigned x=163;x<179;++x)GE_REQUIRE(get(pic,x,42,1)==0 && get(pic,x,42,2)==255);
            if(hi)GE_REQUIRE(get(pic,179,42,1)>=30 && get(pic,179,42,1)<=34);
            GE_REQUIRE(get(take(hi,0.f),96,45,0)==255);
        }
        GE_REQUIRE(wide.rgba==take(true,72.f).rgba);
    }
    d->idle();d->verify();
    std::cout<<"PASS thin lens, coverage, no spill, resize, stale targets, repeat, samples="<<d->stats().samples<<"\n";
}
static void check_silhouette(unsigned samples){
    platform::Window win(L"MAJOTO | depth slope",512,256,false);
    auto d=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,samples});
    const Vertex v[]={{{-.5f,-.5f,.20f}},{{-.5f,.5f,.20f}},{{.5f,.5f,.80f}},{{.5f,-.5f,.80f}}};
    const std::uint32_t indices[]={0,1,2,0,2,3};
    auto vs=shader("Softbox.vsEdge.dxil"),ps=shader("Softbox.psEdge.dxil");
    Draw surface{d->pipeline(Pass::opaque,vs,ps),d->mesh(v,indices),d->texture({1,1,{255,255,255,255}})};
    auto outline=surface;
    outline.pipeline=d->pipeline(Pass::silhouette,vs,ps);
    Draw read{d->pipeline(Pass::post,shader("ToonRamp.vs.dxil"),shader("Softbox.psRead.dxil"))};
    for(bool large:{false,true}){
        read.params[2]=large?2.f:1.f;
        auto sample=[&](bool biased){
            d->begin({0,0,0,0});
            expect_error("silhouette",[&]{d->draw(outline);});
            d->begin_target(large?Target::scene2x:Target::scene);
            d->draw(surface);
            auto taps=biased?outline:surface;taps.params[0]=2.25f;
            for(int k=0;k<4;++k){taps.params[1]=float(k);d->draw(taps);}
            d->end_target();d->draw(read);
            return d->end(true,false);
        };
        const auto raw=sample(false),ink=sample(true);
        GE_REQUIRE(ink.rgba==sample(true).rgba);
        auto red=[](const auto& frame,int x,int y){return frame.rgba.at(4*(y*512+x));};
        // The same translated geometry must fail with ordinary forward depth.
        GE_REQUIRE(red(raw,260,111)==255);
        for(int y=64;y<192;++y)for(int x=128;x<384;++x)
            GE_REQUIRE(red(ink,x,y)==0&&ink.rgba.at(4*(y*512+x)+1)==255);
        for(int x:{127,384})GE_REQUIRE(red(ink,x,123)==255);
        for(int y:{63,192})GE_REQUIRE(red(ink,261,y)==255);
        // The tap extends to x=125.75 and 386.25. The boundary pixel
        // may contain covered MSAA samples, its outside neighbour cannot.
        std::cout<<"boundary samples="<<samples<<" large="<<large<<" left="<<int(red(ink,125,128))
                 <<" right="<<int(red(ink,386,128))<<"\n";
        GE_REQUIRE(red(ink,125,128)<=128&&red(ink,386,128)<=128);
        GE_REQUIRE(red(ink,124,128)==0&&red(ink,387,128)==0);
    }
    d->idle();d->verify();
    std::cout<<"PASS sloped surface, four edges, scene 1x/2x MSAA "<<samples<<"\n";
}
static void check_softbox(){
    platform::Window win(L"MAJOTO | studio reflector",512,256,false);
    auto d=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,1});
    Draw draw{d->pipeline(Pass::triangle,shader("ToonRamp.vs.dxil"),shader("Softbox.ps.dxil"))};
    auto capture=[&](){d->begin({0,0,0,0});d->draw(draw);return d->end(true,false);};
    const auto image=capture();
    GE_REQUIRE(image.width==512 && image.height==256 && capture().rgba==image.rgba);
    auto at=[&](int x,int y,int c=1){return int(image.rgba.at(((64*y+32)*512+x*64+32)*4+c));};
    for(int c=0;c<3;++c){
        GE_REQUIRE(at(5,0,c)>at(1,0,c) && at(1,0,c)>at(0,0,c));
        GE_REQUIRE(at(6,0,c)>at(7,0,c));
        GE_REQUIRE(at(2,0,c)==at(0,0,c) && at(3,0,c)==at(0,0,c));
        GE_REQUIRE(std::abs(at(4,0,c)-(c?194:230))<=1);
        GE_REQUIRE(at(1,1,c)==at(0,1,c));
        GE_REQUIRE(at(4,2,c)>at(5,2,c) && at(5,2,c)>at(0,2,c));
        for(int k:{1,2,3})GE_REQUIRE(at(k,2,c)==at(0,2,c));
        GE_REQUIRE(at(0,3,c)==at(1,3,c) && at(2,3,c)>at(1,3,c)+30);
    }
    GE_REQUIRE(at(4,1,0)>at(3,1,0) && at(3,1,0)>at(2,1,0));
    GE_REQUIRE(at(2,1,2)>at(2,1,1) && at(2,1,1)>at(2,1,0));
    auto studio=[&](int x,int y,int c){return int(image.rgba.at((y*512+x*64+32)*4+c));};
    for(int c=0;c<3;++c){
        GE_REQUIRE(studio(5,8,c)>studio(0,8,c));
        for(int k:{2,3,4})GE_REQUIRE(studio(k,8,c)==studio(0,8,c));
        for(int k:{1,4})GE_REQUIRE(studio(k,24,c)==studio(0,24,c));
        GE_REQUIRE(at(4,3,c)>at(6,3,c) && at(6,3,c)>at(5,3,c) && at(5,3,c)>at(3,3,c));
        GE_REQUIRE(std::abs(at(7,3,c)-38)<=1);
    }
    // Right-facing cheeks are illuminated by the right light and the
    // mirrored test must agree. Ink, unpigmented skin and dye are excluded.
    for(int c=0;c<3;++c){
        GE_REQUIRE(studio(1,76,c)>studio(2,76,c)+6);
        GE_REQUIRE(studio(1,76,c)==studio(3,76,c));
        GE_REQUIRE(studio(4,76,c)==studio(0,76,c));
        GE_REQUIRE(std::abs(studio(7,76,c)-31)<=1);
        GE_REQUIRE(studio(1,112,c)>studio(3,112,c));
        GE_REQUIRE(studio(4,112,c)==studio(0,112,c));
        GE_REQUIRE(std::abs(studio(7,112,c)-23)<=1);
    }
    for(int c=0;c<3;++c){
        GE_REQUIRE(studio(1,138,c)>=253 && studio(2,138,c)>=253);
        for(int k:{5,6})GE_REQUIRE(studio(k,138,c)==studio(3,138,c));
        // An unresolved strip still carries light. With unit footprint,
        // the summed convolution gives 0.440888 before the shoulder.
        GE_REQUIRE(studio(3,138,c)<studio(4,138,c) && studio(4,138,c)<studio(1,138,c));
        GE_REQUIRE(studio(0,166,c)==studio(3,166,c));
        GE_REQUIRE(studio(1,242,c)==studio(0,242,c) && studio(2,242,c)==studio(0,242,c));
        GE_REQUIRE(studio(3,242,c)>studio(4,242,c) && studio(4,242,c)>studio(0,242,c));
        GE_REQUIRE(studio(4,242,c)==studio(5,242,c) && std::abs(studio(7,242,c)-20)<=1);
        GE_REQUIRE(studio(2,166,c)==studio(4,166,c));
        GE_REQUIRE(studio(5,166,c)==studio(0,166,c));
        GE_REQUIRE(std::abs(studio(7,166,c)-20)<=1);
        GE_REQUIRE(studio(1,200,c)==studio(2,200,c));
        GE_REQUIRE(studio(6,200,c)==studio(0,200,c));
        GE_REQUIRE(studio(4,200,c)==studio(0,200,c));
        GE_REQUIRE(std::abs(studio(5,200,c)-23)<=1);
    }
    GE_REQUIRE(std::abs(studio(4,138,1)-155)<=1);
    GE_REQUIRE(studio(0,138,1)==87 && studio(3,138,1)<100);
    std::cout<<"silk green base/centre/side "<<studio(0,166,1)<<" "<<studio(1,166,1)<<" "<<studio(2,166,1)
             <<" residual "<<studio(0,178,1)<<" "<<studio(1,178,1)<<" "<<studio(2,178,1)<<"\n";
    GE_REQUIRE(studio(1,166,1)<=studio(0,166,1) && studio(2,166,1)>studio(0,166,1));
    GE_REQUIRE(std::abs(studio(0,178,1)-128)<=1 && std::abs(studio(1,178,1)-105)<=1
               && std::abs(studio(2,178,1)-148)<=1);
    GE_REQUIRE(studio(1,200,1)<studio(0,200,1) && studio(3,200,1)>studio(0,200,1));
    std::cout<<"PASS enamel strip and pin, undersampling, shadow, silk shoulder, moving pigment, cloth and ink\n";
    GE_REQUIRE(studio(5,76,2)>studio(5,76,0)+2);
    GE_REQUIRE(studio(6,76,1)>studio(0,76,1)+6);
    GE_REQUIRE(studio(1,112,0)>studio(2,112,0)+5);
    GE_REQUIRE(studio(1,112,0)>studio(5,112,0)+7);
    GE_REQUIRE(studio(1,112,0)>studio(6,112,0)+1);
    std::cout<<"PASS head-space key, symmetry, painted ink, neck, pale fibre angle, dye and coverage\n";
    GE_REQUIRE(studio(1,8,1)<studio(0,8,1) && studio(1,8,2)>studio(0,8,2));
    GE_REQUIRE(studio(2,24,0)>studio(0,24,0)+15 && studio(3,24,2)>studio(0,24,2));
    for(int c=0;c<3;++c){
        GE_REQUIRE(studio(0,52,c)>=254 && studio(1,52,c)==studio(0,52,c));
        for(int k=2;k<8;++k)GE_REQUIRE(studio(k,52,c)<=1);
    }
    std::cout<<"PASS strip reflection, mirrored tangent, degeneracy, opposed key and undersampling\n";
    d->idle();d->verify();
    std::cout<<"PASS reflector falloff, pigment, neck, facing, dark cloth, shadow side, repeat\n";
}
static void check_fill(){
    platform::Window win(L"MAJOTO | toon fill",512,256,false);
    auto d=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,1});
    Draw draw{d->pipeline(Pass::triangle,shader("ToonRamp.vs.dxil"),shader("Fill.ps.dxil"))};
    auto capture=[&](){d->begin({0,0,0,0});d->draw(draw);return d->end(true,false);};
    const auto image=capture();
    GE_REQUIRE(image.width==512 && image.height==256 && capture().rgba==image.rgba);
    auto at=[&](int x,int y,int c=1){return int(image.rgba.at((y*512+x)*4+c));};
    for(int y=0;y<128;++y)for(int x=0;x<256;++x)for(int c=0;c<3;++c)
        GE_REQUIRE(std::abs(at(x,y,c)-at(511-x,y,c))<=1);
    GE_REQUIRE(at(120,64,0)>at(120,64,2) && at(120,64,2)>at(120,64));
    GE_REQUIRE(at(120,64)+8<at(255,64) && at(120,64)+8<at(120,28));
    for(int c=0;c<3;++c){
        for(int x:{16,80,144})GE_REQUIRE(std::abs(at(x,160,c)-217)<=1);
        GE_REQUIRE(at(270,160,c)>at(206,160,c));
        GE_REQUIRE(std::abs(at(16,220,c)-31)<=1);
        for(int x:{80,144})GE_REQUIRE(std::abs(at(x,220,c)-189)<=1);
        GE_REQUIRE(at(206,220,c)>200 && at(272,220,c)==0 && at(338,220,c)==255);
    }
    GE_REQUIRE(at(410,220)>at(410,220,0) && at(410,220,0)>at(410,220,2));
    d->idle();d->verify();
    std::cout<<"PASS bilateral skin / bridge / ink / neck / exposure / fibre / background / repeat, cheek="
             <<at(120,64,0)<<","<<at(120,64)<<","<<at(120,64,2)<<"\n";
}
static void check_fibre(){
    platform::Window win(L"MAJOTO | fibre and cheek",512,256,false);
    auto d=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,1});
    Draw draw{d->pipeline(Pass::triangle,shader("ToonRamp.vs.dxil"),shader("Fibre.ps.dxil"))};
    auto test=[&](){d->begin({0,0,0,0});d->draw(draw);return d->end(true,false);};
    const auto image=test();
    GE_REQUIRE(image.width==512 && image.height==256 && image.rgba==test().rgba);
    auto at=[&](int x,int y,int c=1){return int(image.rgba[(512*y+x)*4+c]);};
    for(int y=0;y<128;++y)for(int x=0;x<128;++x)for(int c=0;c<3;++c){
        GE_REQUIRE(std::abs(at(x,y,c)-at(255-x,y,c))<=1);
        for(int j:{2,3}){
            GE_REQUIRE(std::abs(at(128*j+x,y,c)-245)<=1);
            GE_REQUIRE(std::abs(at(128*j+x,y+128,c)-31)<=1);
        }
    }
    GE_REQUIRE(at(120,64)-at(8,64)>20);
    GE_REQUIRE(at(64,192,2)-at(192,192,2)>12);
    d->idle();d->verify();
    std::cout<<"PASS cheek mirrored, pigment and neck masks / fibre and degenerate / repeat, cheek G="
             <<at(8,64)<<","<<at(120,64)<<" fibre B="<<at(64,192,2)<<","<<at(192,192,2)<<"\n";
}
static void check_iris(){
    platform::Window win(L"MAJOTO | iris",512,512,false);
    auto d=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,1});
    Draw draw{d->pipeline(Pass::triangle,shader("ToonRamp.vs.dxil"),shader("Iris.ps.dxil"))};
    auto test=[&](){d->begin({0,0,0,0});d->draw(draw);return d->end(true,false);};
    auto image=test();
    GE_REQUIRE(image.width==512 && image.height==512 && image.rgba==test().rgba);
    for(int panel=0;panel<4;++panel){
        double centre=0.;unsigned strong=0;
        for(int y=0;y<384;++y)for(int x=0;x<128;++x){
            auto p=&image.rgba[(512*y+panel*128+x)*4];
            if(y>=128||x==0||x==127){
                GE_REQUIRE(std::abs(int(p[0])-128)<=1&&std::abs(int(p[1])-64)<=1&&
                           std::abs(int(p[2])-191)<=1&&p[3]==0);
            }else if(p[1]>190){centre+=x+.5;++strong;}
        }
        GE_REQUIRE(strong>=65 && strong<=140);
        centre/=strong;
        GE_REQUIRE(std::abs(centre-64.*(1.23+.30*(-.75+.5*panel)))<.7);
        auto hair=&image.rgba[(512*448+panel*128+64)*4];
        if(panel==0)GE_REQUIRE(hair[0]>35 && hair[2]>50);
        else GE_REQUIRE(std::abs(int(hair[0])-24)<=1 && std::abs(int(hair[2])-33)<=1);
        std::cout<<"iris panel="<<panel<<" highlight centre="<<centre<<" pixels="<<strong<<"\n";
    }
    draw.params[0]=1.f;
    auto painted=test();
    GE_REQUIRE(painted.rgba==test().rgba);
    double previous=-1.;
    for(int panel=0;panel<4;++panel){
        double mass=0.,moment=0.;
        for(int y=0;y<384;++y)for(int x=0;x<128;++x){
            const auto i=(512*y+panel*128+x)*4;
            auto p=&painted.rgba[i];
            GE_REQUIRE(p[3]==image.rgba[i+3]);
            if(y>=128||x==0||x==127){
                for(int c=0;c<3;++c)GE_REQUIRE(p[c]==image.rgba[i+c]);
            }else{
                GE_REQUIRE(p[1]<110); // No second white dot on painted irises.
                if(y>65&&p[1]>68){mass+=p[1]-68;moment+=(x+.5)*(p[1]-68);}
            }
        }
        GE_REQUIRE(mass>1000. && moment/mass>previous+5.);
        previous=moment/mass;
        std::cout<<"painted iris panel="<<panel<<" soft reflection centre="<<previous<<"\n";
    }
    d->idle();d->verify();
    std::cout<<"PASS iris GPU / four key positions / closed, distant and outer ring unchanged / hair sheen, grazing, pigment / exact repeat\n";
}
static void check_toon(){
    platform::Window win(L"MAJOTO | toon transfer",512,128,false);
    auto device=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,1});
    auto& gpu=*device;
    Draw ramp{};
    ramp.pipeline=gpu.pipeline(Pass::triangle,shader("ToonRamp.vs.dxil"),shader("ToonRamp.ps.dxil"));
    auto render=[&](){
        gpu.begin({0,0,0,0});
        gpu.draw(ramp);
        return gpu.end(true,false);
    };
    const auto img=render();
    GE_REQUIRE(img.width==512&&img.height==128&&render().rgba==img.rgba);
    auto smooth=[](double t){
        t=std::clamp(t,0.,1.);
        return t*t*(3.-2.*t);
    };
    for(unsigned y=0;y<img.height;++y){
        const unsigned band=y/32;
        const double knee=.20+.24*band;
        const double g=band==3?.84:.018*(band+1);
        auto transfer=[&](double x){
            return x<=knee?std::max(0.,x):1.-(1.-knee)*(1.-knee)/(x+1.-2.*knee);
        };
        for(unsigned j=0;j<img.width;++j){
            const double x=(j+.5)/512.,half=std::max(.02,.03*band);
            const double ink=band==3?0.:1.-smooth(std::abs(.5-x)/(2.*g));
            const double expected[]{transfer(3.25*x-.15),smooth((x-.5+half)/(2.*half)),ink,std::min(.6,x)};
            const auto offset=(y*img.width+j)*4;
            for(unsigned c=0;c<4;++c){
                const int actual=img.rgba[offset+c];
                GE_REQUIRE(std::abs(actual-255.*expected[c])<=1.);
                if(j&&c!=2)GE_REQUIRE(actual>=img.rgba[offset+c-4]);
                if(c==2)GE_REQUIRE(actual==img.rgba[4*(y*512+511-j)+2]);
            }
        }
    }
    gpu.idle();gpu.verify();
    std::cout<<"PASS toon GPU 512x128, 4 knees and depths, monotonic response, symmetric contour, minification, exact replay\n";
}
static void check_coverage(unsigned samples,DepthOrder order){
    platform::Window win(L"MAJOTO | subpixel coverage",413,231,false);
    auto device=create_d3d12(win.surface(),{true,{},order,samples});
    auto& gpu=*device;
    Draw pattern{gpu.pipeline(Pass::triangle,shader("ToonRamp.vs.dxil"),shader("Coverage.ps.dxil"))};
    Draw invalid{gpu.pipeline(Pass::sky,shader("Bootstrap.vs.dxil"),shader("Bootstrap.ps.dxil"))};
    for(int w:{413,508,413}){
        const int h=w==413?231:302;
        gpu.resize(w,h);
        auto draw=[&](bool high){
            gpu.begin({1,1,1,0});
            gpu.begin_range("coverage");
            if(high){
                gpu.begin_target(Target::supersampled);
                expect_error("incompatible",[&]{gpu.draw(invalid);});
            }
            gpu.draw(pattern);
            if(high)gpu.end_target();
            gpu.end_range();
            return gpu.end(true,false);
        };
        auto plain=draw(false);
        auto basic=gpu.last_profile().target_bytes;
        const auto result=draw(true);
        GE_REQUIRE(gpu.last_profile().target_bytes>basic);
        GE_REQUIRE(result.width==unsigned(w)&&result.height==unsigned(h));
        auto used=gpu.last_profile().target_bytes;
        // Check every pixel against an independently evaluated 4x4 kernel,
        // including the first column and the opposite edge of the viewport.
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            int sum[3]{};
            constexpr int weights[]{1,3,3,1};
            for(int v=0;v<4;++v)for(int u=0;u<4;++u){
                int sx=std::clamp(x*2+u-1,0,w*2-1),sy=std::clamp(y*2+v-1,0,h*2-1);
                int k=weights[u]*weights[v];
                if(sx==0)sum[0]+=k;
                if(sy==3)sum[1]+=k;
                if((sx+sy*2)%5==0)sum[2]+=k;
            }
            auto i=4*(y*w+x);
            for(int c=0;c<3;++c)GE_REQUIRE(std::abs(int(result.rgba[i+c])-(sum[c]*255+32)/64)<=1);
            GE_REQUIRE(result.rgba[i+3]==255);
        }
        GE_REQUIRE(draw(true).rgba==result.rgba);
        GE_REQUIRE(draw(false).rgba==plain.rgba);
        GE_REQUIRE(gpu.last_profile().target_bytes==used);
    }
    if(order==DepthOrder::reversed){
        gpu.resize(2560,1440);
        auto bytes=[&](bool high){
            gpu.begin({0,0,0,1});
            gpu.begin_range("allocation");
            if(high)gpu.begin_target(Target::supersampled);
            gpu.draw(pattern);
            if(high)gpu.end_target();
            gpu.end_range();
            (void)gpu.end(true,false);
            return gpu.last_profile().target_bytes;
        };
        auto basic=bytes(false),refined=bytes(true);
        GE_REQUIRE(refined>basic&&bytes(false)==refined);
        std::cout<<"1440p samples="<<gpu.stats().samples<<" extra_bytes="<<refined-basic<<std::endl;
    }
    gpu.idle();gpu.verify();
    std::cout<<"PASS detail samples="<<gpu.stats().samples<<" reversed="<<(order==DepthOrder::reversed)
             <<" odd/even resize, kernel, edges, replay, native restore"<<std::endl;
}
static void check_local_shadow(){
    platform::Window win(L"MAJOTO | local shadow",768,320,false);
    {
        auto disabled=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,1});
        disabled->begin({0,0,0,0});
        expect_error("disabled",[&]{disabled->begin_shadow(ShadowLayer::local);});
        disabled->end(false,false);disabled->idle();disabled->verify();
    }
    auto d=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,4,true});
    auto quad=[&](float width,float height){
        Vertex v[]={{{-width,-height,0},{},{},{0,1}},{{-width,height,0},{},{},{0,0}},
                    {{width,height,0},{},{},{1,0}},{{width,-height,0},{},{},{1,1}}};
        const std::uint32_t indices[]={0,1,2,0,2,3};
        return d->mesh(v,indices);
    };
    Image mask{64,1,std::vector<std::uint8_t>(256,255)};
    for(int i=29;i<35;i++)mask.rgba[4*i+3]=0;
    Draw caster{d->pipeline(Pass::masked_shadow,shader("MaskedShadow.vs.dxil"),shader("MaskedShadow.ps.dxil")),
                quad(.16f,.105f),d->texture(mask)};
    Draw receiver{d->pipeline(Pass::solid,shader("LocalShadow.vs.dxil"),shader("LocalShadow.ps.dxil")),
                  quad(1,1),caster.texture};
    caster.params[16]=caster.params[21]=caster.params[26]=caster.params[31]=1;
    caster.params[47]=.28f;
    auto render=[&](float height,float slope,float origin,bool enabled=true){
        caster.local_origin=receiver.local_origin={origin,3.f,1.f};
        caster.params[19]=origin;caster.params[23]=3;caster.params[27]=1+height;
        caster.params[12]=receiver.params[12]=slope;
        caster.params[14]=receiver.params[14]=1;
        d->begin({0,0,0,0});
        d->begin_shadow();d->end_shadow();
        d->begin_shadow(ShadowLayer::local);
        if(enabled)d->draw(caster);
        d->end_shadow();
        d->draw(receiver);
        return d->end(true,false);
    };
    auto nearImage=render(.054f,0,0);
    auto farImage=render(.25f,0,0);
    auto blank=render(.054f,0,0,false);
    auto tilted=render(.1f,.48f,0);
    auto moved=render(.054f,0,17.f);
    GE_REQUIRE(nearImage.rgba==render(.054f,0,0).rgba);
    auto sample=[](const Image& i,unsigned x,int channel=0){return int(i.rgba.at(4*(i.width*(i.height/2)+x)+channel));};
    auto centre=nearImage.width/2;
    GE_REQUIRE(sample(nearImage,centre)==0&&sample(nearImage,centre+80)>245&&sample(nearImage,centre-80)>245);
    GE_REQUIRE(sample(tilted,centre)>245&&sample(tilted,centre-64)<12);
    int contact=0,distant=0;
    for(unsigned x=0;x<nearImage.width;++x){
        GE_REQUIRE(sample(nearImage,x,1)==0&&sample(nearImage,x,2)==255&&sample(blank,x)==0);
        GE_REQUIRE(std::abs(sample(nearImage,x)-sample(moved,x))<=2);
        if(x>centre+120){
            if(sample(nearImage,x)>4&&sample(nearImage,x)<251)++contact;
            if(sample(farImage,x)>4&&sample(farImage,x)<251)++distant;
        }
    }
    GE_REQUIRE(contact>0&&distant>contact*2);
    d->resize(640,380);
    auto resized=render(.054f,0,0);
    GE_REQUIRE(sample(resized,320)==0&&sample(resized,400)>245);
    d->idle();d->verify();
    std::cout<<"PASS local cutout, gap, light angle, disabled, clear, translate, repeat, resize, independent sun, penumbra="
             <<contact<<"/"<<distant<<" px\n";
}
static void check_shadow_atlas(){
    platform::Window win(L"MAJOTO | shadow atlas",640,320,false);
    {
        auto disabled=create_d3d12(win.surface(),{true,{},DepthOrder::forward,1,true});
        disabled->begin({0,0,0,0});
        expect_error("disabled",[&]{disabled->begin_shadow(ShadowLayer::atlas);});
        disabled->end(false,false);disabled->idle();disabled->verify();
    }
    auto d=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,4,true,true});
    auto quad=[&](float w,float h){
        Vertex v[]={{{-w,-h,0},{},{},{0,1}},{{-w,h,0},{},{},{0,0}},
                    {{w,h,0},{},{},{1,0}},{{w,-h,0},{},{},{1,1}}};
        const std::uint32_t indices[]={0,1,2,0,2,3};
        return d->mesh(v,indices);
    };
    auto large=quad(1,1);
    Image mask{64,1,std::vector<std::uint8_t>(256,255)};
    for(int i=28;i<36;++i)mask.rgba[4*i+3]=0;
    Draw caster{d->pipeline(Pass::masked_shadow,shader("AtlasCaster.vs.dxil"),shader("AtlasCaster.ps.dxil")),
                quad(.15f,.1f),d->texture(mask)};
    Draw receiver{d->pipeline(Pass::solid,shader("ShadowAtlas.vs.dxil"),shader("ShadowAtlas.ps.dxil")),
                  large,caster.texture};
    caster.params[16]=caster.params[21]=caster.params[26]=caster.params[31]=1;
    caster.params[45]=.28f;
    auto blocker=caster;
    blocker.mesh=large;
    blocker.texture=d->texture({1,1,{255,255,255,255}});
    auto render=[&](int tile,int read,float depth=.08f,float tilt=0.f,float origin=0.f){
        caster.local_origin=receiver.local_origin={origin,0.f,0.f};
        caster.params[19]=origin;caster.params[27]=depth;
        caster.params[12]=receiver.params[12]=tilt;
        caster.params[14]=receiver.params[14]=1;
        caster.params[46]=float(tile);
        receiver.params[46]=float(read);
        d->begin({0,0,0,0});
        d->begin_shadow();d->end_shadow();
        d->begin_shadow(ShadowLayer::local);d->end_shadow();
        d->begin_shadow(ShadowLayer::atlas);
        for(int i=0;i<4;i++)if(i!=tile){
            blocker.params[14]=1;blocker.params[27]=.12f;
            blocker.params[46]=float(i);
            d->draw(blocker);
        }
        if(tile>=0)d->draw(caster);
        d->end_shadow();
        d->draw(receiver);
        return d->end(true,false);
    };
    auto sample=[](const Image& i,unsigned x,int c=0){
        return int(i.rgba.at(4*(i.width*(i.height/2)+x)+c));
    };
    auto base=render(0,0);
    for(int i=0;i<4;i++){
        auto a=render(i,i);
        GE_REQUIRE(a.rgba==base.rgba);
        GE_REQUIRE(sample(a,320)==0&&sample(a,240)>248&&sample(a,400)>248);
        GE_REQUIRE(sample(render(i,(i+1)%4),320)>248);
        GE_REQUIRE(sample(render(i,i,.10f,.55f),320)>242);
        auto moved=render(i,i,.08f,0.f,11.f);
        auto behind=render(i,i,-.12f);
        for(unsigned x=0;x<a.width;x++){
            GE_REQUIRE(sample(a,x,1)==255&&sample(a,x,2)==255);
            GE_REQUIRE(sample(behind,x)==0);
            GE_REQUIRE(std::abs(sample(a,x)-sample(moved,x))<=2);
        }
    }
    d->resize(768,368);
    auto after=render(3,3);
    GE_REQUIRE(sample(after,384)==0&&sample(after,288)>248);
    d->idle();d->verify();
    std::cout<<"PASS atlas 4 tiles, clipped neighbours, alpha gap, lamp shift, front/back, translate, independent maps, resize\n";
}
static void check_transmission(){
    platform::Window win(L"MAJOTO | layered filters",512,256,false);
    {
        auto disabled=create_d3d12(win.surface(),{true,{},DepthOrder::forward,1,false,true});
        disabled->begin({0,0,0,0});
        expect_error("disabled",[&]{disabled->begin_shadow(ShadowLayer::filter_front);});
        disabled->end(false,false);disabled->idle();disabled->verify();
    }
    auto d=create_d3d12(win.surface(),{true,{},DepthOrder::reversed,4,true,false,true});
    auto quad=[&](float radius){
        Vertex vertices[]={{{-radius,-radius,0},{},{},{0,1}},{{-radius,radius,0},{},{},{0,0}},
                          {{radius,radius,0},{},{},{1,0}},{{radius,-radius,0},{},{},{1,1}}};
        const std::uint32_t indices[]={0,1,2,0,2,3};
        return d->mesh(vertices,indices);
    };
    auto plane=quad(1.f);
    Draw first{d->pipeline(Pass::filtered_shadow,shader("FilterCaster.vs.dxil"),shader("FilterCaster.ps.dxil")),
               quad(.19f),d->texture({1,1,{64,128,192,255}})};
    first.params[16]=first.params[21]=first.params[26]=first.params[31]=first.params[14]=1;
    first.params[27]=.10f;
    Draw second=first;
    second.params[27]=.05f;
    second.texture=d->texture({1,1,{192,64,128,128}});
    Draw third=first;
    third.params[27]=.02f;
    third.texture=d->texture({1,1,{0,0,0,255}});
    Draw receiver{d->pipeline(Pass::solid,shader("Transmission.vs.dxil"),shader("Transmission.ps.dxil")),
                  plane,first.texture};
    receiver.params[14]=1;
    d->begin({0,0,0,0});
    expect_error("front",[&]{d->begin_shadow(ShadowLayer::filter_back);});
    expect_error("Invalid pass",[&]{d->draw(first);});
    d->begin_shadow(ShadowLayer::filter_front);
    expect_error("Invalid pass",[&]{d->draw(receiver);});
    d->end_shadow();
    expect_error("rear filter",[&]{d->draw(receiver);});
    expect_error("rear filter",[&]{d->begin_shadow(ShadowLayer::atlas);});
    expect_error("Incomplete frame",[&]{d->end(false,false);});
    d->begin_shadow(ShadowLayer::filter_back);d->end_shadow();
    d->end(false,false);
    auto render=[&](std::initializer_list<Draw> sheets,float z=0.f,int tile=0,float origin=0.f){
        d->begin({0,0,0,0});
        expect_error("front",[&]{d->begin_shadow(ShadowLayer::filter_back);});
        receiver.params[44]=z;receiver.params[46]=float(tile);
        receiver.local_origin={origin,0,0};
        for(int layer=0;layer!=2;++layer){
            d->begin_shadow(layer?ShadowLayer::filter_back:ShadowLayer::filter_front);
            for(auto sheet:sheets){
                sheet.params[44]=float(layer);sheet.params[46]=float(tile);
                sheet.local_origin=receiver.local_origin;sheet.params[19]=origin;
                d->draw(sheet);
            }
            // A large sheet in an adjacent tile must not bleed across the seam.
            auto neighbour=third;
            neighbour.mesh=plane;neighbour.params[44]=float(layer);
            neighbour.params[46]=float(tile^1);neighbour.params[27]=.14f;
            d->draw(neighbour);
            d->end_shadow();
        }
        d->draw(receiver);
        return d->end(true,false);
    };
    auto check=[](const Image& im,int r,int g,int b,unsigned x=0){
        auto k=4*(im.width*(im.height/2)+(x?x:im.width/2));
        GE_REQUIRE(std::abs(int(im.rgba.at(k))-r)<=2 && std::abs(int(im.rgba.at(k+1))-g)<=2 &&
                   std::abs(int(im.rgba.at(k+2))-b)<=2);
    };
    const auto base=render({first,second});
    // 8-bit input T1 * ((1-alpha2)+alpha2*T2), normalized by 255.
    check(base,56,80,144);
    auto clear=first;clear.params[27]=.12f;
    clear.texture=d->texture({1,1,{255,255,255,255}});
    GE_REQUIRE(base.rgba==render({clear,second,first}).rgba);
    check(render({first,second},.14f),255,255,255);
    check(render({second,first},.075f),64,128,192);
    check(render({second}),223,159,191);
    check(render({first}),64,128,192);
    GE_REQUIRE(base.rgba==render({third,second,first}).rgba);
    GE_REQUIRE(base.rgba==render({first,first,second}).rgba);
    for(int tile=0;tile<4;++tile){
        GE_REQUIRE(render({second,first},0,tile).rgba==base.rgba);
        check(render({first,second},0,tile,11.f),56,80,144);
        check(render({},0,tile),255,255,255);
    }
    Image holes{64,1,std::vector<std::uint8_t>(256,0)};
    for(int i=0;i<64;++i)holes.rgba[i*4+3]=(i<26||i>=38)?255:0;
    auto mask=first;mask.texture=d->texture(holes);
    const auto aperture=render({mask,second});
    check(aperture,223,159,191);
    check(aperture,0,0,0,160);
    receiver.params[45]=2;
    check(render({}),0,0,0); // No luminous outline under a front-facing key.
    receiver.params[45]=1;
    auto edge=render({}),tinted=render({first,second});
    auto pixel=4*(edge.width*(edge.height/2)+edge.width/2);
    for(unsigned c=0;c<3;++c){
        GE_REQUIRE(edge.rgba[pixel+c]>32);
        GE_REQUIRE(std::abs(int(tinted.rgba[pixel+c])-int(std::lround(
            edge.rgba[pixel+c]*base.rgba[pixel+c]/255.)))<=2);
    }
    receiver.params[45]=0;
    d->resize(620,348);
    check(render({second,first},0,3),56,80,144);
    d->idle();d->verify();
    std::cout<<"PASS transmission RGB 56/80/144, front / between / behind, alpha hole, order, duplicate, third omitted, four tiles, clear, resize\n";
}
int main(int argc,char** argv) try {
    if(argc==2 && std::string_view(argv[1])=="--transmission"){check_transmission();return 0;}
    if(argc==2 && std::string_view(argv[1])=="--shadow-atlas"){check_shadow_atlas();return 0;}
    if(argc==2 && std::string_view(argv[1])=="--local-shadow"){check_local_shadow();return 0;}
    if(argc==2 && std::string_view(argv[1])=="--coverage"){
        for(auto n:{1u,2u,4u})for(auto order:{DepthOrder::forward,DepthOrder::reversed})check_coverage(n,order);
        return 0;
    }
    if(argc==2 && std::string_view(argv[1])=="--toon"){check_toon();return 0;}
    if(argc==2 && std::string_view(argv[1])=="--fibre"){check_fibre();return 0;}
    if(argc==2 && std::string_view(argv[1])=="--silhouette"){for(auto s:{1u,2u,4u})check_silhouette(s);return 0;}
    if(argc==2 && std::string_view(argv[1])=="--softbox"){check_softbox();return 0;}
    if(argc==2 && std::string_view(argv[1])=="--fill"){check_fill();return 0;}
    if(argc==2 && std::string_view(argv[1])=="--sample-lens"){for(auto s:{1u,2u,4u})for(bool stable:{false,true})check_sample_lens(s,stable);return 0;}
    if(argc==2 && std::string_view(argv[1])=="--lens"){for(auto s:{1u,2u,4u})check_lens(s);return 0;}
    if(argc==2 && std::string_view(argv[1])=="--portrait"){for(auto s:{1u,2u,4u})check_portrait(s);return 0;}
    if(argc==2 && std::string_view(argv[1])=="--iris"){check_iris();return 0;}
    if(argc==2 && std::string_view(argv[1])=="--samples"){
        expect_error("samples",[]{check_samples(3);});
        for(auto n:{1u,2u,4u})check_samples(n);
        std::cout<<"PASS MSAA coverage / HDR / shadow / resize / replay\n";
        return 0;
    }
    platform::Window win(L"MAJOTO | GPU validation",640,360,false);
    auto hwnd=static_cast<HWND>(win.surface().handle);
    PostMessageW(hwnd,WM_KEYDOWN,'W',0);
    GE_REQUIRE(win.poll() && win.input().held['W'] && win.input().pressed['W']);
    PostMessageW(hwnd,WM_KEYUP,'W',0);
    GE_REQUIRE(win.poll() && !win.input().held['W'] && !win.input().pressed['W']);
    expect_error("No compatible",[&]{create_d3d12(win.surface(),{true,"no-such-adapter"});});
    auto device=create_d3d12(win.surface(),{true,argc>1?argv[1]:""});
    auto& gpu=*device;
    auto s=gpu.stats();
    std::cout<<s.adapter<<" | dedicated="<<(s.dedicated>>20)<<" MiB, budget="<<(s.budget>>20)<<" MiB, debug="<<s.debug<<'\n';
    expect_error("DXIL",[&]{gpu.pipeline(Pass::solid,{},{});});
    expect_error("texture size",[&]{gpu.texture({99999,1,{}});});
    std::array<std::byte,80> packed{};
    expect_error("levels",[&]{gpu.compressed(8,4,BlockFormat::bc4,5,packed);});
    expect_error("byte count",[&]{gpu.compressed(8,4,BlockFormat::bc4,4,packed);});
    expect_error("material texture",[&]{gpu.material({},{});});
    auto rg=gpu.compressed(8,4,BlockFormat::bc5,4,packed);
    auto r=gpu.compressed(8,4,BlockFormat::bc4,4,Bytes(packed).first(40));
    auto rgb=gpu.compressed(8,4,BlockFormat::bc7,4,packed);
    expect_error("device lost",[]{test_driver_error(false);});
    expect_error("memory allocation",[]{test_driver_error(true);});
    Draw tri{};
    tri.pipeline=gpu.pipeline(Pass::triangle,shader("Bootstrap.vs.dxil"),shader("Bootstrap.ps.dxil"));
    gpu.begin({0,0,0,1});
    gpu.draw(tri);
    auto img=gpu.end(true,false);
    GE_REQUIRE(img.rgba[0]==0 && img.rgba[4*(img.width*(img.height/2)+img.width/2)+1]>70);
    Vertex v[4]{
        {{-1,-1,.5f},{0,0,1},{1,1,1,1},{0,1}},{{1,-1,.5f},{0,0,1},{1,1,1,1},{1,1}},
        {{1,1,.5f},{0,0,1},{1,1,1,1},{1,0}},{{-1,1,.5f},{0,0,1},{1,1,1,1},{0,0}}};
    std::uint32_t indices[]={0,1,2,2,3,0};
    Draw q{};
    q.pipeline=gpu.pipeline(Pass::solid,shader("Scene.vs.dxil"),shader("Scene.ps.dxil"));
    q.mesh=gpu.mesh(v,indices);
    q.texture=gpu.texture({2,2,{255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255}});
    q.texture=gpu.material(q.texture,{rg,r,rgb,{}});
    rg.reset();r.reset();rgb.reset();
    for(int j=0;j<4;++j) { q.params[j*5]=q.params[16+j*5]=q.params[32+j]=1; }
    q.params[44]=2;
    {
        std::array<Image,2> maps{{{3,5,std::vector<std::uint8_t>(60,255)},
                                  {2,2,{255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255}}}};
        GE_REQUIRE(gpu.upload_rgba({}).empty());
        auto bad=maps;bad[1].rgba.pop_back();
        expect_error("texture size",[&]{gpu.upload_rgba(bad);});
        auto sample=[&](TexturePtr t){
            Draw d=q;d.texture=t;gpu.begin({0,0,0,1});gpu.draw(d);
            return gpu.end(true,false).rgba;
        };
        const auto expected=sample(gpu.texture(maps[1]));
        auto first=std::async(std::launch::async,[&]{return gpu.upload_rgba(maps);});
        gpu.begin({0,0,0,1});
        auto next=std::async(std::launch::async,[&]{return gpu.upload_rgba(maps);});
        gpu.draw(q);auto reference=gpu.end(true,false);
        auto a=first.get(),b=next.get();maps={};
        GE_REQUIRE(a.size()==2&&b.size()==2);
        GE_REQUIRE(sample(a[1])==expected&&sample(b[1])==expected);
        GE_REQUIRE(sample(a[0])!=expected&&sample(b[0])==sample(a[0]));
        std::cout<<"PASS independent texture batches, invalid length, two workers, odd row pitch, exact frame\n";
    }
    for(unsigned j=0;j<12;++j){
        unsigned w=503+47*(j%3),h=321+31*(j%4);
        win.resize(w,h);
        GE_REQUIRE(win.poll());
        auto surface=win.surface();
        GE_REQUIRE(surface.width==w && surface.height==h);
        gpu.resize(w,h);
        gpu.begin({0,0,0,1});
        gpu.draw(q);
        // Draw a black occluded quad last to verify depth testing.
        auto behind=q;
        behind.params[27]=.25f;
        behind.params[32]=behind.params[33]=behind.params[34]=0;
        gpu.draw(behind);
        img=gpu.end(true,false);
        GE_REQUIRE(img.width==w && img.height==h);
        for(unsigned y=0;y<2;++y) for(unsigned x=0;x<2;++x) {
            auto k=4*((h*(1+2*y)/4)*w+w*(1+2*x)/4);
            for(unsigned i=0;i<3;++i) GE_REQUIRE((i==2*y+x || x*y==1)?img.rgba[k+i]>248:img.rgba[k+i]<7);
        }
    }
    gpu.idle(); // retire the last depth-test draw before isolating the lifetime check
    test_texture_retirement(gpu,q);
    gpu.verify();
    s=gpu.stats();
    GE_REQUIRE(s.completed==s.submitted);
    std::cout<<"PASS triangle / 12 resize + texture + depth / GPU gated release / fence "<<s.completed<<"/"<<s.submitted<<'\n';
    return 0;
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
