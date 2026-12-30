#include "Renderer/Globe.hpp"
#include "Renderer/ChartLayer.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <utility>
#include <vector>
namespace ge::render {
using namespace world::space;
using namespace math;
namespace {
rhi::Image globe_texture(const EarthAtlas& atlas){
    constexpr int w=EarthAtlas::cols,h=EarthAtlas::rows;
    rhi::Image image{w,h,{}};image.rgba.resize(w*h*4);
    for(int i=0;i<w*h;++i){
        const int z=atlas.height(i)+11000;
        image.rgba[4*i]=std::uint8_t(z>>8);
        image.rgba[4*i+1]=std::uint8_t(z);
        image.rgba[4*i+2]=atlas.land(i)?255:0;
    }
    // Light halos encode the city inventory, not satellite night imagery.
    for(auto& city:atlas.cities()){
        int x=int(std::lround(city.location.longitude_deg*12))+w;
        int y=int(std::lround((90-city.location.latitude_deg)*12));
        double k=std::log1p(city.population/100000.)*.65+.61;
        for(int j=-10;j<=10;++j)for(int i=-10;i<=10;++i){
            if(y+j<0 || y+j>=h)continue;
            auto& dot=image.rgba[4*((y+j)*w+(x+i)%w)+3];
            auto u=std::min(255.,(80.+k*50.)*std::exp(-(i*i+j*j)/(k*k)));
            dot=std::max(dot,std::uint8_t(u));
        }
    }
    return image;
}
struct Guide {
    const EarthAtlas& atlas;
    Vec3 origin,east,north,normal;
    double tan_x,tan_y,width,height;
    Visibility seen;
    std::vector<rhi::Vertex> verts;
    std::vector<std::uint32_t> ix;
    struct P {double x,y;};
    std::vector<std::pair<std::size_t,P>> sites;
    P project(Vec3 p) const{
        auto q=p-origin;
        auto z=std::max(1.,-dot(q,normal));
        return {dot(q,east)*width/(2*tan_x*z),dot(q,north)*height/(2*tan_y*z)};
    }
    bool outside(P a,P b) const{
        return std::min(a.x,b.x)>width*.5+6 || std::max(a.x,b.x)<-width*.5-6 ||
               std::min(a.y,b.y)>height*.5+6 || std::max(a.y,b.y)<-height*.5-6;
    }
    void quad(P a,P b,P c,P d,unsigned rgb){
        auto base=std::uint32_t(verts.size());
        for(auto p:{a,b,c,d}) verts.push_back({{float(2*p.x/width),float(2*p.y/height),.1f},
            {0,0,1},{float((rgb>>16)&255)/255,float((rgb>>8)&255)/255,float(rgb&255)/255,1},{0,0}});
        for(auto i:{0,1,2,0,2,3})ix.push_back(base+i);
    }
    void line(P a,P b){
        if(outside(a,b))return;
        auto dx=b.x-a.x,dy=b.y-a.y,r=std::hypot(dx,dy);
        if(r<.04)return;
        const auto scale=height/1080.;
        auto u=-dy/r*std::max(.85,.97*scale),v=dx/r*std::max(.85,.97*scale);
        quad({a.x-u,a.y-v},{a.x+u,a.y+v},{b.x+u,b.y+v},{b.x-u,b.y-v},0xffd293);
        ++seen.segments;
    }
    void road(Vec3 a,Vec3 b){
        auto before=project(a),after=project(b);
        if(outside(before,after))return;
        int n=std::max(1,int(std::ceil(length(b-a)/4000.)));
        for(int j=1;j<n;++j){
            auto p=from_ecef(a+(b-a)*(double(j)/n));
            auto ground=atlas.sample(p.latitude_deg,p.longitude_deg);
            p.height_m=ground.land?ground.meters:0.;
            auto q=project(to_ecef(p));
            line(before,q);before=q;
        }
        line(before,after);
    }
    void build(Vec3 target,double altitude){
        const double reach=1.15*altitude*std::hypot(tan_x,tan_y)+15000.;
        auto points=atlas.road_points();
        for(auto& strip:atlas.roads()){
            auto diff=strip.center-target;
            if(dot(diff,diff)>std::pow(reach+strip.radius,2))continue;
            auto n=seen.segments;
            for(auto j=strip.start+1;j<strip.start+strip.count;++j)road(points[j-1],points[j]);
            if(seen.segments!=n)++seen.lines;
        }
        for(auto& city:atlas.cities()){
            auto pos=to_ecef(city.location);
            if(length(pos-target)>reach)continue;
            auto c=project(pos);if(outside(c,c))continue;
            sites.emplace_back(&city-atlas.cities().data(),c);
            double radius=std::max(4.2,6.5*height/1080.)*(city.population>2000000?1.45:1.);
            for(unsigned color:{0x0b2533u,0x8cf6dfu,0x062232u}){
                quad({c.x-radius,c.y},{c.x,c.y+radius},{c.x+radius,c.y},{c.x,c.y-radius},color);
                radius*=.66;
            }
            ++seen.sites;
        }
    }
};
struct Chart : ChartLayer {
    using ChartLayer::ChartLayer;
    void paint(const Survey& s,const std::vector<std::pair<std::size_t,Guide::P>>& cities,
               const std::vector<std::wstring>& names){
        const double d=std::clamp(std::min(width/1480.,height/886.),.65,2.3);
        if(width<660 || height<380)return;
        constexpr std::wstring_view title[]={L"太阳",L"水星",L"金星",L"地球",L"火星",L"木星",L"土星",L"天王星",L"海王星",L"月球"};
        const double x=26*d,y=26*d;
        tile(x,y,249*d,157*d,bg);
        tile(x,y,3*d,157*d,mint);
        text(x+18*d,y+13*d,.49*d,L"MAJOTO    /    ATLAS",mint);
        text(x+18*d,y+40*d,.99*d,title[s.body],white);
        const auto code=s.body==3?L"WGS 84":L"SIM";
        text(x+134*d,y+48*d,.51*d,code,dim);
        text(x+18*d,y+89*d,.54*d,std::format(L"高度   {:.1f} km",s.altitude/1000.),white);
        text(x+18*d,y+119*d,.49*d,std::format(L"{:.3f} {}    {:.3f} {}",std::abs(s.latitude),
            s.latitude>=0?L"N":L"S",std::abs(s.longitude),s.longitude>=0?L"E":L"W"),dim);
        auto legend=std::wstring_view(L"0-9  天体      B  北京      V  道路      C  云层      L  日照      G  经纬网      H  隐藏界面");
        double w=text(0,0,.48*d,legend,dim,false);
        double l=(width-w)*.5;
        if(l>24*d){
            tile(l-18*d,height-61*d,w+36*d,38*d,bg);
            text(l,height-51*d,.48*d,legend,white);
        }
        if(s.body==3 && s.altitude<=1400000. && s.roads){
            tile(width-248*d,y,222*d,64*d,bg);
            text(width-230*d,y+10*d,.44*d,L"NATURAL EARTH   1:10M",mint);
            text(width-230*d,y+34*d,.49*d,L"城市与主干道概化图",white);
        }
        std::vector<std::array<double,4>> list;
        for(const auto& [i,p]:cities){
            auto cx=p.x+width*.5,cy=height*.5-p.y;
            double sz=(i<100?.59:.48)*d;
            double tw=text(0,0,sz,names[i],white,false)+14*d;
            double tx=cx+11*d,ty=cy-15*d;
            if(tx+tw>width-9*d || tx<9*d || ty<12*d || ty>height-99*d ||
               (tx<282*d && ty<193*d) || (tx+tw>width-250*d && ty<103*d)) continue;
            bool free=true;
            for(auto box:list) if(tx<box[2]+7*d && tx+tw>box[0]-7*d && ty<box[3]+3*d && ty+32*d>box[1])free=false;
            if(!free)continue;
            list.push_back({tx,ty,tx+tw,ty+30*d});
            tile(tx,ty,tw,30*d,bg);
            text(tx+7*d,ty+(30*d-36*sz)*.5,sz,names[i],i<100?mint:white);
            if(list.size()>=45)break;
        }
    }
};
}
Globe::Globe(const EarthAtlas& atlas,const Catalog& system,rhi::Device& device):atlas_(atlas),system_(system),gpu_(device){
    std::wstring alphabet=L"太阳水星金地球火木土天王海月高度公里北南东西地形轨道区域城市道路缩放拖动旋转经纬网云层日照帮助返回聚落车公主光照静态地图时钟自转空格视角切换视图开关隐藏界面北京跳转概化数据表层示意低精度模拟导航附近图集程序外观周围自由观测日夜演示";
    alphabet+=L"与干体";
    for(int i=32;i<127;++i)alphabet+=wchar_t(i);
    for(const auto& city:atlas.cities()){
        names_.push_back(platform::wide_utf8(city.zh));alphabet+=names_.back();
    }
    font_.emplace(alphabet);type_=gpu_.texture(font_->atlas);font_->atlas={};
    auto dir=platform::executable_directory()/"Shaders";
    background_.pipeline=gpu_.pipeline(rhi::Pass::solid,platform::read_file(dir/"Globe.vs.dxil"),platform::read_file(dir/"Globe.ps.dxil"));
    rhi::Vertex triangle[3]{};
    triangle[0].position[0]=-1;triangle[0].position[1]=-1;
    triangle[1].position[0]=3;triangle[1].position[1]=-1;
    triangle[2].position[0]=-1;triangle[2].position[1]=3;
    for(auto& v:triangle)v.position[2]=.75f;
    const std::uint32_t indices[]{0,1,2};
    background_.mesh=gpu_.mesh(triangle,indices);
    background_.texture=gpu_.texture(globe_texture(atlas_));
}
rhi::Image Globe::draw(const Survey& s){
    gpu_.resize(s.width,s.height);
    const auto& body=system_.at(s.body);
    auto frame=system_.surface(s.body,{s.latitude,s.longitude,0});
    auto up=frame.offset_ecef({0,1,0}),east=frame.offset_ecef({1,0,0}),north=frame.offset_ecef({0,0,-1});
    auto origin=frame.to_ecef({0,s.altitude,0});
    // Use the same local frame and the same hierarchy as the world simulation.
    auto camera=system_.surface_position(s.body,frame,{0,s.altitude,0},s.seconds);
    auto relative=system_.center(s.body,s.seconds).relative_to(camera);
    auto eye=inertial_to_fixed(relative*(-1.),s.seconds,body.rotation_period_s,body.obliquity_deg);
    auto light=unit(up*.78+north*.34-east*.57).value();
    if(s.lights && s.body!=0){
        auto ray=system_.center(0,s.seconds).relative_to(system_.center(s.body,s.seconds));
        light=inertial_to_fixed(unit(ray).value(),s.seconds,body.rotation_period_s,body.obliquity_deg);
    }
    auto& p=background_.params;
    auto write=[&](int i,Vec3 value){p[i]=float(value.x);p[i+1]=float(value.y);p[i+2]=float(value.z);};
    const double y=.41421356237,x=y*s.width/s.height;
    write(0,up);write(4,east);write(8,north);write(16,eye*(1./body.radius_m));p[19]=float(s.altitude/body.radius_m);
    p[36]=float(x);p[37]=float(y);p[38]=s.body==3?float(earth_semimajor_m/earth_semiminor_m):1.f;
    p[39]=float(std::fmod(s.seconds/90000.,100.));
    write(40,light);p[44]=float(s.clouds);p[45]=float(s.body);p[46]=float(s.grid);
    if(!cached_ || s.latitude!=last_.latitude || s.longitude!=last_.longitude || s.altitude!=last_.altitude ||
        s.width!=last_.width || s.height!=last_.height || s.roads!=last_.roads || s.body!=last_.body ||
        s.hud!=last_.hud || s.lights!=last_.lights || s.clouds!=last_.clouds){
        layer_.reset();labels_.reset();visible_={};
        Guide overlay{atlas_,origin,east,north,up,x,y,double(s.width),double(s.height),{},{},{},{}};
        if(s.body==3 && s.roads && s.altitude<=1400000.){
            overlay.build(frame.origin_ecef(),s.altitude);
            if(!overlay.ix.empty()) layer_=gpu_.stream(overlay.verts,overlay.ix);
            visible_=overlay.seen;
        }
        if(s.hud){
            Chart chart{*font_,double(s.width),double(s.height)};
            chart.paint(s,overlay.sites,names_);
            if(!chart.ix.empty()) labels_=gpu_.stream(chart.verts,chart.ix);
        }
        last_=s;cached_=true;
    }
    gpu_.begin({0,0,0,1});
    gpu_.begin_range("Surface");gpu_.draw(background_);gpu_.end_range();
    if(layer_){
        auto overlay=background_;overlay.mesh=layer_;overlay.params[47]=1;
        gpu_.begin_range("Roads");gpu_.draw(overlay);gpu_.end_range();
    }
    if(labels_){
        auto labels=background_;labels.mesh=labels_;labels.params[47]=2;labels.texture=type_;
        gpu_.begin_range("Chart");gpu_.draw(labels);gpu_.end_range();
    }
    return gpu_.end(s.capture,!s.capture);
}
}
