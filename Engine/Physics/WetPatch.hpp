#pragma once
#include "Shallow.hpp"
#include "LocalWind.hpp"
#include "Core/Math.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

// A finite test tray with a translating bed height, conserved water columns
// and Lagrangian parcels. All lengths and liquid volumes are SI.
namespace ge::physics::water {
class WetPatch {
public:
    using Vec=math::Vec3;
    struct Parcel {
        Vec pos,velocity;
        double volume,age;
        unsigned seed;
        double fines{}; // suspended solid volume held by this spray parcel
    };
    struct Ledger {
        double initial{},rain{},removed{},outside{},launched{},returned{};
        double infiltrated{},siltOutlet{},siltOutside{},siltLaunch{},siltReturn{};
    };
    struct Contact {
        Vec centre,right,velocity;
        double sign,normal,slip;
    };
    struct Response {
        Vec force{};
        double depth{},power{};
    };
    static constexpr double cell=.125,area=cell*cell,maxHeight=.25;
    static constexpr std::size_t capacity=4096;
private:
    friend class PorousBed;
    Grid grid_;
    bool coupled_{};
    double left_,back_,time_{};
    std::uint32_t serial_=312667U;
    Ledger book_{};
    std::vector<Parcel> spray_;
    Balance internal_{};
    double random(){
        serial_=serial_*1664525U+1013904223U;
        return double(serial_>>8)/16777216.;
    }
    static double take(Column& c,double amount){
        if(c.h<=0.||amount<=0.)return 0.;
        const auto lost=std::min(c.h,amount);
        const double f=(c.h-lost)/c.h;
        c.h-=lost;c.qx*=f;c.qz*=f;
        return lost*area;
    }
    static double extract(Column& c,double depth,double& solids){
        if(c.h>0.&&depth>0.&&c.s>0.){
            const double fines=c.s*std::min(1.,depth/c.h);
            solids+=fines*area;c.s-=fines;
        }
        return take(c,depth);
    }
    void limit(Column& c){
        // Bounded outlet and horizontal mixing protect the shallow solver
        // from concentrating a whole airborne parcel in a nearly dry cell.
        if(c.h>maxHeight)book_.removed+=extract(c,c.h-maxHeight,book_.siltOutlet);
        const double ss=c.qx*c.qx+c.qz*c.qz;
        const double maxFlux=c.h*2.25;
        if(ss>maxFlux*maxFlux){
            const double scale=maxFlux/std::sqrt(ss);
            c.qx*=scale;c.qz*=scale;
        }
    }
    static void requireStep(double dt){
        if(!(dt>0.&&dt<=1./120.))throw std::invalid_argument("wet patch substep");
    }
public:
    WetPatch(int nx,int nz,double x0,double z0,double fill):grid_(nx,nz,cell),left_(x0),back_(z0){
        if(!(std::isfinite(x0)&&std::isfinite(z0)&&fill>=0.&&fill<=maxHeight))
            throw std::invalid_argument("wet patch initial conditions");
        for(int j=0;j<nz;j++)for(int i=0;i<nx;i++)grid_.at(i,j).h=fill;
        book_.initial=fill*area*nx*nz;
        spray_.reserve(512);
    }
    int nx()const{return grid_.nx();}
    int nz()const{return grid_.nz();}
    double x(int i)const{return left_+i*cell;}
    double z(int j)const{return back_+j*cell;}
    double time()const{return time_;}
    const Column& at(int i,int j)const{return grid_.at(i,j);}
    const auto& parcels()const{return spray_;}
    const auto& ledger()const{return book_;}
    bool contains(double px,double pz)const{
        return px>=left_-.5*cell&&px<x(nx())-.5*cell&&pz>=back_-.5*cell&&pz<z(nz())-.5*cell;
    }
    int col(double px)const{return std::clamp(int(std::floor((px-left_)/cell+.5)),0,nx()-1);}
    int row(double pz)const{return std::clamp(int(std::floor((pz-back_)/cell+.5)),0,nz()-1);}
    double depth(double px,double pz)const{
        if(!contains(px,pz))return 0.;
        const double i=std::clamp((px-left_)/cell,0.,double(nx()-1));
        const double j=std::clamp((pz-back_)/cell,0.,double(nz()-1));
        int i0=int(i),i1=std::min(nx()-1,i0+1),j0=int(j),j1=std::min(nz()-1,j0+1);
        double u=i-i0,v=j-j0;
        return (1.-std::max(u,v))*at(i0,j0).h+std::min(u,v)*at(i1,j1).h+
            (v>u?(v-u)*at(i0,j1).h:(u-v)*at(i1,j0).h);
    }
    template<class Surface>void refresh(Surface surface){
        // Keep water volume in each cell when the underlying solid changes.
        for(int j=0;j<nz();j++)for(int i=0;i<nx();i++){
            const double y=surface(x(i),z(j));
            if(!std::isfinite(y))throw std::invalid_argument("invalid ground height");
            grid_.at(i,j).bed=y;
        }
    }
    double stored()const{
        double v=0.;for(auto& c:grid_.cells())v+=c.h*area;
        return v;
    }
    double airborne()const{
        double v=0.;for(auto& p:spray_)v+=p.volume;
        return v;
    }
    double residual()const{
        return book_.initial+book_.rain-book_.removed-book_.outside-book_.infiltrated-stored()-airborne();
    }
    Response interact(const Contact& p,double dt){
        requireStep(dt);
        if(!(p.normal>=0.&&std::isfinite(p.normal+p.slip+p.velocity.x+p.velocity.z+p.centre.x+p.centre.z)
           &&std::abs(p.sign)==1.&&std::abs(math::dot(p.right,p.right)-1.)<1.e-5&&p.right.y==0.))
            throw std::invalid_argument("invalid wet patch contact");
        Response out{};
        if(p.normal==0.||!contains(p.centre.x,p.centre.z))return out;
        const double speed=std::hypot(p.velocity.x,p.velocity.z);
        const double load=std::clamp(p.normal/35000.,0.,1.5);
        const double work=std::min(16.,speed+.56*std::abs(p.slip));
        // Integrate drag and volume displacement over the track width.
        for(int k=-2;k<=2;++k){
            const auto point=p.centre+p.right*(k*.112);
            if(!contains(point.x,point.z))continue;
            auto& c=grid_.at(col(point.x),row(point.z));
            const double h=c.h;
            out.depth+=h*.2;
            if(h<.0001)continue;
            Vec relative{p.velocity.x-c.qx/h,0.,p.velocity.z-c.qz/h};
            const double m=std::hypot(relative.x,relative.z);
            const double coeff=std::min(500.*.112*h*.40*load*m,.35*1000.*area*h/dt);
            auto resistance=relative*(-coeff);
            out.force=out.force+resistance;out.power+=coeff*m*m;
            c.qx-=resistance.x*dt/(area*1000.);
            c.qz-=resistance.z*dt/(area*1000.);
            const double spread=.6*h*work*dt*load*k;
            c.qx+=spread*p.right.x;c.qz+=spread*p.right.z;
            limit(c);
        }
        if(work<.35||spray_.size()>=capacity||out.depth<.001)return out;
        // Draw water from an actual wet outer contact. One sample represents
        // a small group of droplets, including the fine mist in the renderer.
        const auto atEdge=p.centre+p.right*(p.sign*(.13+.13*random()));
        if(!contains(atEdge.x,atEdge.z))return out;
        auto& c=grid_.at(col(atEdge.x),row(atEdge.z));
        if(c.h<.001)return out;
        const double top=c.bed+c.h;
        const double fraction=std::min(.44,work*dt*.54*load);
        double fines=0.;
        const double volume=extract(c,c.h*fraction,fines);
        book_.siltLaunch+=fines;
        if(volume<=0.)return out;
        book_.launched+=volume;
        const double kick=std::sqrt(work)*(.72+random()*.94);
        Vec velocity=p.velocity*(.22+.42*random())+p.right*(p.sign*kick*(.52+.80*random()));
        velocity.y=kick*(.51+.64*random());
        spray_.push_back({{atEdge.x,top+.018,atEdge.z},velocity,volume,0.,serial_,fines});
        return out;
    }
    void advance(double dt,double mmPerHour,bool drain,Vec wind={},LocalWind local={}){
        requireStep(dt);
        if(!(mmPerHour>=0.&&mmPerHour<=500.)||!std::isfinite(wind.x+wind.z))
            throw std::invalid_argument("invalid patch weather");
        time_+=dt;
        std::size_t kept=0;
        for(auto p:spray_){
            p.age+=dt;
            p.velocity.y-=9.81*dt;
            if(local){
                // One visual parcel stands for multiple droplets, not a solid ball
                // of the entire conserved volume. Diameter is a game preset.
                p.velocity=LocalWind::entrain(p.velocity,local.at(p.pos),.0025,1000.,dt);
            }else{
                const double f=dt*.92;
                p.velocity.x+=(wind.x-p.velocity.x)*f;
                p.velocity.z+=(wind.z-p.velocity.z)*f;
            }
            p.pos=p.pos+p.velocity*dt;
            if(!contains(p.pos.x,p.pos.z)){book_.outside+=p.volume;book_.siltOutside+=p.fines;continue;}
            auto& c=grid_.at(col(p.pos.x),row(p.pos.z));
            if(p.pos.y<=c.bed+c.h||p.age>3.){
                const double dh=p.volume/area;
                c.h+=dh;c.qx+=dh*p.velocity.x;c.qz+=dh*p.velocity.z;
                c.s+=p.fines/area;book_.siltReturn+=p.fines;
                limit(c);book_.returned+=p.volume;
            }else spray_[kept++]=p;
        }
        spray_.resize(kept);
        const double rain=dt*mmPerHour/3600000.;
        book_.rain+=rain*area*nx()*nz();
        if(rain>0.||drain)for(int j=0;j<nz();j++)for(int i=0;i<nx();i++){
            auto& c=grid_.at(i,j);c.h+=rain;
            if(drain)book_.removed+=extract(c,.005*dt,book_.siltOutlet);
            limit(c);
        }
        Boundary bc{};bc.friction=true;bc.externalBed=coupled_;
        grid_.step(dt,bc,internal_);
        for(int j=0;j<nz();j++)for(int i=0;i<nx();i++)limit(grid_.at(i,j));
    }
};
}
