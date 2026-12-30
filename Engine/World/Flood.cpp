#include "World/Flood.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace ge::world {
using namespace physics;
namespace {
using namespace water;
double gate_lift(double tick){return std::clamp((tick-30.)/60.,0.,1.);}
double absmax(double x,double y){return std::max(std::abs(x),std::abs(y));}
void require(bool ok,const char* reason){
    if(!ok) throw std::runtime_error(reason);
}
}
Flood::Flood(const assets::Package& package,bool divert,Mode mode,unsigned lastTick)
    :graph_(package.flow),program_(graph_),lastTick_(lastTick),mode_(mode),grid_(water::channel(mode==Mode::precision,divert)){
    require(lastTick_>=duration&&lastTick_<=120*hz,"invalid water observation window");
    auto support=initial(package.scene).bridge;
    strength_=support.limit;bridge_=support.id;
    state_.diverted=divert;
    frame_=grid_.measure();initial_bed_=frame_.bed;initial_soil_=frame_.soil;
    verify();invalidate_geometry();
}
void Flood::invalidate_geometry(){
    static std::atomic_uint64_t counter=0;
    revision_=counter.fetch_add(1,std::memory_order_relaxed)+1;
}
void Flood::schedule(){
    if(!paused_ || state_.tick || mode_!=Mode::realtime) throw std::logic_error("schedule needs a new paused realtime trial");
    scheduled_=true;
}
double Flood::damage() const{return std::min(1.,state_.bridge_impulse/strength_);}
double Flood::gate() const{return gate_lift(state_.tick);}
void Flood::break_dam(){
    auto& s=state_;s.breach=s.tick;
    for(int side:{-1,1}) for(unsigned j=0;j<3;++j){
        s.debris.push_back({1000+unsigned(s.debris.size()),{16.35,1.+1.8*j,3.5*side},
            {0.,0.,0.},0.,side*(.8+.2*j)});
    }
}
void Flood::break_bridge(bool local){
    auto& s=state_;
    auto output=program_.run({s.bridge_impulse,strength_,local},s.variables);
    s.fracture=s.tick;++s.events;s.local_break=local;
    s.road=output.close;s.variables=output.variables;
    if(local && output.alarm) ++alarms_;
    for(unsigned i=0;i<10;++i){
        s.debris.push_back({2000+i,{44.,2.18,double(i)-4.5},{0,0,0},0.,i%2?1.6:-1.35});
    }
}
void Flood::couple(double dt){
    auto& s=state_;
    // Drag is removed from fluid momentum exactly once, before the next flux solve.
    const double area=grid_.area(),rho=1000.;
    if(!s.fracture){
        double impulse=0;
        for(int j=0;j<grid_.nz();++j){
            if(std::abs(grid_.z(j))>=5) continue;
            auto& c=grid_.at(int(44/grid_.dx())-1,j);
            if(c.h<.01 || c.qx<=0) continue;
            const double u=c.qx/c.h;
            const double wet=std::min(1.9,c.h);
            const double force=.5*rho*1.12*.24*wet*grid_.dx()*u*u;
            double take=std::min(force*dt,.35*rho*area*c.qx);
            double old=c.qx;
            c.qx-=take/(rho*area);impulse+=take;
            s.exchange_error+=std::abs((c.qx-old)*rho*area+take);
        }
        s.bridge_impulse+=impulse;
        s.force=impulse/dt;s.max_force=std::max(s.force,s.max_force);
    }else s.force=0;
    for(auto& piece:s.debris){
        bool stone=piece.id<2000;
        double mass=stone?1550.:180.,radius=stone?.56:.15;
        auto& c=grid_.sample(piece.p.x,piece.p.z);
        double wet=std::clamp((c.h+c.bed-piece.p.y+radius)/(2*radius),0.,1.);
        if(c.h>.001 && wet>0){
            double ux=c.qx/c.h-piece.v.x,uz=c.qz/c.h-piece.v.z;
            double relative=std::sqrt(ux*ux+uz*uz);
            double mw=c.h*rho*area;
            double k=std::min(.5*rho*wet*(stone?1.1:.58)*relative*dt,.8/(1./mass+1./mw));
            auto exchange=[&](double& q,double& v,double& sum,double impulse){
                auto q0=q,v0=v;
                q-=impulse/(rho*area);v+=impulse/mass;
                sum+=impulse;
                s.exchange_error+=std::abs((q-q0)*rho*area+(v-v0)*mass);
            };
            exchange(c.qx,piece.v.x,s.drag_x,ux*k);
            exchange(c.qz,piece.v.z,s.drag_z,uz*k);
        }
        piece.v.y+=(wet*(stone?.57:1.85)-1)*9.81*dt;
        piece.v.y/=1+wet*dt*3;
        piece.p=piece.p+piece.v*dt;piece.angle+=piece.spin*dt;
        piece.spin/=1+dt*wet;
        auto bound=[](double& p,double& v,double a,double b){
            if(p<a || p>b){p=std::clamp(p,a,b);v*=-.24;}
        };
        bound(piece.p.x,piece.v.x,16.1,63.8);bound(piece.p.z,piece.v.z,-15.8,15.8);
        double bottom=grid_.sample(piece.p.x,piece.p.z).bed+radius;
        if(piece.p.y<bottom){
            piece.p.y=bottom;piece.v.y=std::max(0.,piece.v.y*(-.14));
            piece.v.x/=1+dt*3;piece.v.z/=1+dt*3;piece.spin/=1+dt*4;
        }
    }
}
bool Flood::advance(bool local,Fault conversion,water::Audit* audit){
    if(paused_ || state_.tick>=lastTick_) return false;
    auto& s=state_;
    const int count=mode_==Mode::precision?4:1;
    const double dt=1./(hz*count);
    for(int k=0;k<count;++k){
        double aperture=gate_lift(s.tick+(k+.5)/count);
        double panel=grid_.step(dt,{true,s.breach!=0,true,true,aperture},s.balance,audit);
        if(aperture>0 && !s.breach) s.panel_impulse+=panel;
        couple(dt);
    }
    ++s.tick;
    frame_=grid_.measure();
    std::array<num::Value,2> ports{{{frame_.depth,num::metre},{.10,num::metre}}};
    if(auto error=samples_.commit(s.tick-sample_start_,ports))
        throw std::runtime_error(error.node+" "+error.port+" "+error.reason);
    s.max_depth=std::max(s.max_depth,frame_.depth);s.max_level=std::max(s.max_level,frame_.level);
    s.max_area=std::max(s.max_area,frame_.area);
    if(!s.arrival && frame_.depth>=.10) s.arrival=s.tick;
    if(!s.breach && s.panel_impulse>=panel_limit) break_dam();
    if(!s.fracture && s.bridge_impulse>=strength_) break_bridge(local);
    invalidate_geometry();
    if(scheduled_ && (s.tick==240 || (s.fracture && s.tick==s.fracture+12))){
        paused_=true;
        const Mode target=s.tick==240?Mode::precision:Mode::realtime;
        if(!change(target,conversion)){
            // The tick already committed. Remain paused with a resumable snapshot.
            scheduled_=false;return true;
        }
        scheduled_=true;paused_=false;
    }
    if(s.tick>=lastTick_) paused_=true;
    return true;
}
bool FloodBudget::valid() const{
    return relative_water<=1.e-9 && zone<=1.e-7 && mud<=1.e-7 && momentum<=1.e-5 && coupling<=1.e-6 && soil_zone<=1.e-7;
}
FloodBudget Flood::check() const{
    auto& s=state_;auto& m=frame_;auto& b=s.balance;
    auto zone=std::max({std::abs(m.volume[0]-(water-b.gate)),std::abs(m.volume[1]-b.gate+b.seam),
                        std::abs(m.volume[2]-b.seam)});
    auto momentum=absmax(1000*(m.qx-b.external_x)+s.bridge_impulse+s.drag_x,1000*(m.qz-b.external_z)+s.drag_z);
    auto soil=std::max({std::abs(m.soil[0]-initial_soil_[0]+b.gate_sediment),
        std::abs(m.soil[1]-initial_soil_[1]-b.gate_sediment+b.seam_sediment),
        std::abs(m.soil[2]-initial_soil_[2]-b.seam_sediment)});
    return {std::abs(m.total()-water)/water,zone,std::abs(m.bed+m.s-initial_bed_),momentum,s.exchange_error,soil};
}
void Flood::verify() const{
    auto& s=state_;
    const auto& depth=depth_time();
    require(sample_start_<=s.tick && depth.tick==s.tick-sample_start_ && depth.valid() &&
        depth.peak>=0 && depth.peak<=s.max_depth && bool(depth.total)==(depth.peak>=.10) &&
        (sample_start_ || (depth.first==s.arrival && depth.peak==s.max_depth)),"invalid depth statistics");
    require(s.tick<=lastTick_ && s.breach<=s.tick && s.fracture<=s.tick && s.arrival<=s.tick,"invalid flood clock");
    require(s.force>=0 && s.max_force>=s.force && s.max_force<1.e10 && s.max_level>=0 &&
        s.max_depth>=0 && s.max_depth<100 && s.max_level<100 && s.max_area>=0 && s.max_area<=1536 &&
        bool(s.arrival)==(s.max_depth>=.10) && (s.arrival || frame_.depth<.10) &&
        s.exchange_error>=0 && s.balance.removed>=0 && s.balance.settled>=0,"invalid sensors");
    require(s.panel_impulse>=0 && s.bridge_impulse>=0 && s.panel_impulse<1e9 && s.bridge_impulse<1e12 &&
        (s.panel_impulse>=panel_limit)==bool(s.breach) && (s.bridge_impulse>=strength_)==bool(s.fracture),"invalid damage");
    require(s.events==unsigned(bool(s.fracture)) && s.debris.size()==(s.breach?6u:0u)+(s.fracture?10u:0u),"bad event count");
    require(!s.fracture || (s.breach && s.fracture>s.breach),"fracture order");
    for(unsigned i=0;i<s.debris.size();++i){
        auto& item=s.debris[i];
        require(item.id==(i<6?1000+i:1994+i) && item.p.x>=16 && item.p.x<=64 && std::abs(item.p.z)<=16 &&
            std::abs(item.p.y)<=100 && math::length(item.v)<200 && std::abs(item.angle)<500 && std::abs(item.spin)<500,"invalid fragment");
    }
    auto expected=s.fracture?program_.run({s.bridge_impulse,strength_,s.local_break}):logic::Execution{};
    require(s.road==expected.close && s.variables==expected.variables && (!s.local_break || s.fracture),"inconsistent flood event");
    require(frame_.minimum>=0 && check().valid(),"invalid water or exchange budget");
}
bool Flood::change(Mode target,Fault fault){
    if(!paused_ || fault==Fault::unsupported || fault==Fault::version ||
        (target!=Mode::realtime && target!=Mode::precision)) return false;
    if(target==mode_) return true;
    using Clock=std::chrono::steady_clock;
    auto start=Clock::now();
    try{
        verify();
        auto next=grid_.convert(target==Mode::precision);
        if(fault==Fault::memory) throw std::bad_alloc();
        auto after=next.measure();
        Transfer t;
        for(int i=0;i<3;++i) t.volume=std::max(t.volume,std::abs(after.volume[i]-frame_.volume[i]));
        t.momentum=absmax(after.qx-frame_.qx,after.qz-frame_.qz);
        t.terrain=absmax(after.bed-frame_.bed,after.s-frame_.s);
        t.grid_bytes=next.bytes()+grid_.bytes();
        if(t.volume>1e-8 || t.momentum>1e-8 || t.terrain>1e-8 || after.minimum<0) return false;
        grid_=std::move(next);frame_=after;mode_=target;
        invalidate_geometry();scheduled_=false;
        t.ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();last_=t;
        return true;
    }catch(const std::exception&){return false;}
}
}
