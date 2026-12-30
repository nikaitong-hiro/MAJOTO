#pragma once
#include "GasVolume.hpp"
#if MAJOTO_HAS_FLOWBOX
#include "ProjectedStart.hpp"
#endif
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace ge::physics {
// Lab coordinates in metres: +X nose to tail, +Y up, +Z across the hull.
// Replay stops at the same 1 ms boundaries as telemetry and file export.
class VolumeStudy {
public:
    using F=GasVolume;
    using Mask=std::vector<std::uint8_t>;
    struct Project {std::wstring name;Mask mask;bool side=false;Mask detailed{};};
    enum class Scene {sphere,block,custom};
    static constexpr double dx=.375;
    static constexpr int nx=56,ny=20,nz=40,frames=10;
    static constexpr int index(int x,int y,int z){return (z*ny+y)*nx+x;}
    bool paused=false,viscous=true,heated=false;
    int wind=0,durationMs=frames;
    bool projected=false;
    F::Reconstruction reconstruction=F::Reconstruction::standard;
    // Samples are exact millisecond boundaries. Never average across a grid change.
    struct Window { int beginMs{},endMs{};F::Loads mean{}; };
    struct Record {int ms;F::Loads impulse;};
    double before{},after{};
private:
    std::vector<Record> history_{{0,{}}};
    Project project_;
    bool measured_=false,expanded_=false,outer_=false;
    Scene scene_;
    F original(bool high)const{
        Mask mask(nx*ny*nz);
        const bool car=scene_==Scene::custom,ball=scene_==Scene::sphere;
        F::V pivot{(car?28.:22.)*dx,(car?3.:10.)*dx,20*dx};
        if(car){
            if(project_.mask.size()!=mask.size()||std::none_of(project_.mask.begin(),project_.mask.end(),
                    [](auto x){return x!=0;}))throw std::invalid_argument("volume model");
            mask=project_.mask;
        }else for(int z=0;z<nz;z++)for(int y=0;y<ny;y++)for(int x=0;x<nx;x++){
            double i=x-21.5,j=y-9.5,k=z-19.5;
            mask[index(x,y,z)]=ball?i*i+j*j+k*k<=4.5*4.5:
                std::abs(i)<4&&std::abs(j)<4&&std::abs(k)<4;
        }
        const double c=std::sqrt(GasFlow::gamma*101325./1.225);
        const double main=c*(ball?2.:car?.1:.45);
        const F::V velocity=car&&project_.side?F::V{double(wind),0.,main}:F::V{main,0.,double(wind)};
        F result({{nx,ny,nz},dx,{1.225,velocity,101325.},
              car?F::Edge::ground:F::Edge::open,pivot,viscous?1.81e-5:0.,
              viscous?.026:0.,viscous&&heated?330.:0.,true,reconstruction}, {}, mask);
        if(car&&measured_){
            if(!high||!hasDetail())throw std::logic_error("detailed shape requires its own grid");
            auto p=result.config();p.dx*=.5;for(auto& n:p.cells)n*=2;
            return F(p,{},project_.detailed);
        }
        if(high)return result.resampled(true);
        return result;
    }
    F create(bool high)const{
        auto src=original(high);
        if(!expanded_)return src;
        // Preserve cell spacing, ground contact and all lever arms. Add
        // ambient cells on both horizontal ends and above the vehicle.
        auto cfg=src.config();
        const int scale=high?2:1;
        const F::I pad{(outer_?12:6)*scale,0,(outer_?11:6)*scale};
        const auto [a,b,c]=cfg.cells;
        cfg.cells={a+2*pad[0],b+(outer_?6:4)*scale,c+2*pad[2]};
        cfg.pivot=cfg.pivot+F::V{pad[0]*cfg.dx,0.,pad[2]*cfg.dx};
        auto [w,h,d]=cfg.cells;
        Mask mask(w*h*d);
        for(int z=0;z<c;z++)for(int y=0;y<b;y++)for(int x=0;x<a;x++)
            mask[((z+pad[2])*h+y)*w+x+pad[0]]=src.solid({x,y,z});
        return F(cfg,{},mask);
    }
    F flow_;
public:
    explicit VolumeStudy(Project p={}):project_(std::move(p)),
        scene_(custom()?Scene::custom:Scene::sphere),flow_(create(false)){}
    const F& flow()const{return flow_;}
    bool custom()const{return !project_.mask.empty();}
    bool hasDetail()const{return custom()&&!project_.detailed.empty();}
    bool measured()const{return measured_;}
    enum class VehicleGrid {coarse,split,measured};
    VehicleGrid vehicleGrid()const{
        return measured_?VehicleGrid::measured:fine()?VehicleGrid::split:VehicleGrid::coarse;
    }
    // A resolution comparison must begin at rest on a fresh field. Unlike
    // transfer(), this never carries gas history from a different grid.
    void restartVehicle(VehicleGrid profile,bool wide,bool outer=false){
        if(outer&&!wide)throw std::invalid_argument("outer extent requires padding");
        if(scene_!=Scene::custom||(profile!=VehicleGrid::coarse&&
           profile!=VehicleGrid::split&&profile!=VehicleGrid::measured))
            throw std::invalid_argument("vehicle study required");
        const bool detail=profile==VehicleGrid::measured;
        if(detail&&(project_.detailed.size()!=8*nx*ny*nz||
           std::none_of(project_.detailed.begin(),project_.detailed.end(),[](auto v){return v!=0;})))
            throw std::invalid_argument("invalid detailed hull");
        auto next=*this;
        next.expanded_=wide;next.outer_=outer;
        next.measured_=detail;
        next.start(Scene::custom,profile!=VehicleGrid::coarse);
        *this=std::move(next);
    }
    void geometry(bool enabled){
        if(scene_!=Scene::custom||!hasDetail())throw std::invalid_argument("no measured geometry");
        if(enabled==measured_)return;
        restartVehicle(enabled?VehicleGrid::measured:VehicleGrid::split,expanded_,outer_);
    }
    Scene scene()const{return scene_;}
    std::wstring title()const{return scene_==Scene::sphere?L"球体  /  激波":
        scene_==Scene::block?L"方体  /  绕流":project_.name;}
    bool side()const{return scene_==Scene::custom&&project_.side;}
    void changeAxis(){
        if(scene_!=Scene::custom)return;
        project_.side=!project_.side;
        start(scene_,fine());
    }
    bool fine()const{return flow_.config().dx==dx*.5;}
    bool expanded()const{return expanded_;}
    bool outer()const{return outer_;}
    void expand(bool enabled){
        if(scene_!=Scene::custom)throw std::invalid_argument("no vehicle flow domain");
        if(enabled==expanded_)return;
        restartVehicle(vehicleGrid(),enabled);
    }
    double time()const{return flow_.stats().time;}
    bool done()const{return time()>=durationMs*.001-1e-13;}
    void start(Scene which,bool high=false){
        if(which==Scene::custom&&!custom())return;
        if(which!=Scene::custom||!high)measured_=false;
        if(which!=Scene::custom)expanded_=outer_=false;
        scene_=which;flow_=create(high);paused=false;before=after=0.;history_={{0,{}}};
#if MAJOTO_HAS_FLOWBOX
        if(projected&&scene_==Scene::custom)flow_=projectedStart(flow_,before,after);
#endif
    }
    bool transfer(){
        if(!paused||measured_)return false;
        flow_=flow_.resampled(!fine());
        history_.clear();
        const int tick=int(std::round(time()*1000.));
        if(std::abs(time()-.001*tick)<1e-13)history_.push_back({tick,flow_.stats().integrated});
        return true;
    }
    const std::vector<Record>& history()const{return history_;}
    Window window(int span=40)const{
        if(span<=0)throw std::invalid_argument("window length");
        if(history_.size()<2)return {};
        const auto& b=history_.back();
        const auto& a=history_[history_.size()-1-std::min(size_t(span),history_.size()-1)];
        return {a.ms,b.ms,(b.impulse+a.impulse*(-1.))*(1000./(b.ms-a.ms))};
    }
    void step(){
        if(done()){paused=true;return;}
        const double next=(std::floor(time()*1000.+1e-10)+1.)*.001;
        flow_.step(next-time());
        if(time()>=next-1.e-13)history_.push_back({int(std::round(next*1000.)),flow_.stats().integrated});
        if(done())paused=true;
    }
    void to(int frame){
        if(frame<0||frame>durationMs||frame*.001+1e-13<time())throw std::invalid_argument("sample time");
        while(time()<frame*.001-1e-13)step();
    }
};
}
