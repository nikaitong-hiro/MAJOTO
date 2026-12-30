#pragma once
#include "GasFlow.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace ge::physics {
// Each cell of the coarse mask covers a 0.375 m square. A project may
// supply a measured projection, independent of the engine's shape library.
class GasStudy {
public:
    using G=GasFlow::Gas;
    using Mask=std::vector<std::uint8_t>;
    static constexpr int W=128,H=64;
    static constexpr double spacing=.375;
    enum class Scene { cylinder, block, tube, custom };
    enum class Plot { pressure, mach, density, temperature, gradient };
    struct Project { std::wstring name;Mask mask; };
    struct Point {double p{},rho{},mach{},kelvin{},u{},v{},schlieren{};bool wall{};};
    static constexpr std::array speeds{.10,.45,.85,1.15,2.};
    explicit GasStudy(Project project={}):project_(std::move(project)){
        if(!project_.mask.empty()){
            if(project_.mask.size()!=W*H||project_.name.empty()||
                std::none_of(project_.mask.begin(),project_.mask.end(),[](auto a){return a!=0;}))
                throw std::invalid_argument("gas study geometry");
            start(Scene::custom,0,false);
        }else start(Scene::cylinder,4,false);
    }
    bool custom()const{return !project_.mask.empty();}
    const std::wstring& name()const{return project_.name;}
    bool tube()const{return scene==Scene::tube;}
    const GasFlow& flow()const{return *grid_;}
    double time()const{return flow().stats().time;}
    double duration()const{return tube()?.2*W*spacing/std::sqrt(100000.):.03;}
    bool done()const{return time()>=duration()-1e-14;}
    int width()const{return flow().width();}
    int height()const{return flow().height();}
    bool fine()const{return width()!=W;}
    double span()const{return span_;}
    double drag()const{
        const auto g=flow().inlet();
        return span_&&g.u?flow().stats().forceX/(.5*g.rho*g.u*g.u*span_):0.;
    }
    Scene geometry()const{return scene;}
    int setting()const{return preset;}
    void start(Scene which,int speed,bool high){
        if(speed<0||speed>=int(speeds.size())||int(which)<0||int(which)>3||
            (which==Scene::custom&&(!custom()||speed!=0)))throw std::invalid_argument("gas study preset");
        Mask mask(W*H);
        std::vector<G> field;
        G in{1.225,0.,0.,101325.};
        in.u=GasFlow::sound(in)*speeds[speed];
        int rows=0;
        if(which==Scene::tube){
            in={1,0.,0.,100000.};
            field.assign(W*H,in);
            for(int i=0;i<W*H;i++)if(i%W>=W/2)field[i]={.125,0.,0.,10000.};
        }else{
            for(int y=0;y<H;y++){
                bool occupied=false;
                for(int x=0;x<W;x++){
                    const double a=x+.5-48,b=y+.5-32;
                    const bool cell=which==Scene::custom?project_.mask[y*W+x]!=0:
                        which==Scene::cylinder?a*a+b*b<36.:std::max(std::abs(a),std::abs(b))<6.;
                    mask[y*W+x]=cell;
                    occupied|=cell;
                }
                rows+=occupied;
            }
        }
        GasFlow next(W,H,spacing,which==Scene::tube?GasFlow::Edge::sealed:GasFlow::Edge::exterior,in,field,mask);
        if(high)next=next.resampled(true);
        grid_=std::move(next);span_=rows*spacing;scene=which;preset=speed;
        paused=false;
    }
    void precision(){
        if(!paused)throw std::logic_error("pause before gas transfer");
        grid_=flow().resampled(!fine());
    }
    bool step(double stop=1.){
        // Identical solver steps during playback, single-stepping and recording.
        // Clip the last substep of each of 30 equal observation intervals.
        const int interval=std::min(30,int(std::floor((time()+1.e-14)*30./duration()))+1);
        const double until=std::min(stop,duration()*(interval/30.));
        if(time()>=until-1e-14)return false;
        grid_->step(until-time());
        if(done())paused=true;
        return true;
    }
    void to(double target){
        if(!std::isfinite(target)||target<time()||target>duration()+1e-12)throw std::invalid_argument("gas sample time");
        while(step(target)){}
    }
    Point probe(int x,int y)const{
        const auto& f=flow();
        if(f.solid(x,y))return {0,0,0,0,0,0,0,true};
        const auto a=f.gas(x,y);
        auto rho=[&](int i,int j){
            return i<0||j<0||i>=width()||j>=height()||f.solid(i,j)?a.rho:f.gas(i,j).rho;
        };
        const auto gx=rho(x+1,y)-rho(x-1,y),gy=rho(x,y+1)-rho(x,y-1);
        return {a.p,a.rho,GasFlow::mach(a),GasFlow::temperature(a),a.u,a.v,
            std::hypot(gx,gy)/(.000001+2.*f.dx()*f.inlet().rho),false};
    }
    bool paused=false;
private:
    Project project_;
    std::optional<GasFlow> grid_;
    Scene scene{};
    int preset{};
    double span_{};
};
}
