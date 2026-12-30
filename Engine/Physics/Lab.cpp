#include "Physics/Lab.hpp"
#include "Core/Diagnostics.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <iomanip>

namespace ge::physics {
namespace {
using math::length;
constexpr double g=9.81;
constexpr Vec3 up{0,1,0};
constexpr double L=8;
using enum Mode;
Vec3 rest(unsigned index){
    return {double(index%Cloth::cols)*Cloth::spacing,-double(index/Cloth::cols)*Cloth::spacing,0};
}
Cell operator+(Cell a,Cell b){return {a.h+b.h,a.q+b.q};}
Cell operator-(Cell a,Cell b){return {a.h-b.h,a.q-b.q};}
Cell operator*(Cell a,double t){return {a.h*t,a.q*t};}
Cell flux(Cell a,Cell b){
    auto velocity=[](Cell c){return c.q/c.h;};
    auto speed=[&](Cell c){return std::abs(velocity(c))+std::sqrt(g*c.h);};
    auto f=[&](Cell c){return Cell{c.q,c.q*velocity(c)+.5*g*c.h*c.h};};
    return (f(a)+f(b)-(b-a)*std::max(speed(a),speed(b)))*.5;
}
}
Cloth::Cloth(){
    for(unsigned i=0;i<points.size();++i) points[i].position=rest(i);
}
void Cloth::advance(double dt,int iterations){
    auto old=points;
    for(unsigned i=cols;i<points.size();++i){
        auto& p=points[i];
        p.velocity=p.velocity*std::exp(-dt*.5)+Vec3{0,-g,3.5}*dt;
        p.position=p.position+p.velocity*dt;
    }
    auto relax=[&](unsigned a,unsigned b,double distance){
        auto& p=points[a].position;auto& q=points[b].position;
        Vec3 v=p-q;double len=length(v);
        double wa=a<cols?0:1,wb=b<cols?0:1;
        if(wa+wb==0 || len<1.e-14) return;
        auto corr=v*((len-distance)/((wa+wb)*len));
        p=p-corr*wa;q=q+corr*wb;
    };
    for(int k=0;k<iterations;++k) for(unsigned i=cols;i<points.size();++i){
        relax(i,i-cols,spacing);
        if(i%cols){
            relax(i,i-1,spacing);
            relax(i,i-1-cols,spacing*std::sqrt(2.));
            relax(i-1,i-cols,spacing*std::sqrt(2.));
        }
    }
    for(unsigned i=cols;i<points.size();++i)
        points[i].velocity=(points[i].position-old[i].position)*(1./dt);
}
double Cloth::stretch() const{
    double peak=0;
    auto test=[&](unsigned a,unsigned b){peak=std::max(peak,std::abs(length(points[a].position-points[b].position)/spacing-1));};
    for(unsigned i=cols;i<points.size();++i){
        test(i,i-cols);if(i%cols)test(i,i-1);
    }
    return peak;
}
double Cloth::anchor_error() const{
    double peak=0;
    for(unsigned i=0;i<cols;++i) peak=std::max(peak,length(points[i].position-rest(i)));
    return peak;
}
Cell Pool::totals() const{
    Cell t{};
    for(auto c:cells) t=t+c;
    return t*(L/cells.size());
}
void Pool::advance(double dt){
    // Conservative finite-volume update with reflecting end walls.
    if(cells.empty()) throw std::invalid_argument("empty pool");
    auto next=cells;
    double ratio=dt*cells.size()/L;
    Cell a=cells.front();
    Cell left=flux({a.h,-a.q},a);
    for(size_t i=0;i<cells.size();++i){
        a=cells[i];
        if(!(a.h>0) || ratio*(std::abs(a.q/a.h)+std::sqrt(g*a.h))>.45)
            throw std::runtime_error("pool stability bound exceeded");
        Cell b=i+1==cells.size()?Cell{a.h,-a.q}:cells[i+1];
        auto right=flux(a,b);
        next[i]=a-(right-left)*ratio;
        if(!(next[i].h>0) || !std::isfinite(next[i].q)) throw std::runtime_error("invalid pool state");
        left=right;
    }
    cells.swap(next);
}
Pool Pool::convert(unsigned n) const{
    if(cells.empty() || !n || n>4096) throw std::invalid_argument("pool resolution");
    Pool out;
    out.cells.resize(n);
    // Both grids cover [0,L]. Intersect cell intervals in integer coordinates.
    const auto m=unsigned(cells.size());
    for(unsigned i=0;i<n;++i){
        for(unsigned j=i*m/n;j*n<(i+1)*m;++j){
            auto overlap=std::min((i+1)*m,(j+1)*n)-std::max(i*m,j*n);
            out.cells[i]=out.cells[i]+cells[j]*(double(overlap)/m);
        }
    }
    return out;
}
Lab::Lab(const scene::Snapshot& source,Mode mode){
    auto& s=state_;
    s.mode=mode;s.rigid=initial(source);s.control=s.rigid;s.control.bridge.limit=18000;
    s.pendulum.position={std::sin(.35),-std::cos(.35),0};
    for(unsigned i=0;i<32;++i){
        double x=(i+.5)*.25-2.45;
        s.pool.cells.push_back({1+.23*std::exp(-x*x*3),0});
    }
    s.pool=s.pool.convert(resolution(mode));
}
void Lab::advance(){
    if(paused_) return;
    auto& s=state_;
    unsigned n=substeps(s.mode);
    double dt=1./(120*n);
    for(unsigned i=0;i<n;++i){
        auto contact=solver_.integrate(s.rigid,{dt});
        if(contact.fracture){
            ++s.events;
            s.impact_time=s.tick/120.+i*dt+contact.time;
        }
        if(solver_.integrate(s.control,{dt}).fracture) ++s.control_events;
        s.drop.position=s.drop.position+s.drop.velocity*dt-up*(.5*g*dt*dt);
        s.drop.velocity=s.drop.velocity-up*(g*dt);
        auto& p=s.pendulum;
        auto previous=p.position;
        p.position=math::unit(p.position+p.velocity*dt-up*(g*dt*dt)).value();
        p.velocity=(p.position-previous)*(1/dt);
        s.cloth.advance(dt,s.mode==precision?10:5);
        s.pool.advance(dt);
    }
    ++s.tick;
}
bool Lab::change(Mode target,Fault fault){
    if(!paused_ || fault==Fault::unsupported || (target!=precision && target!=realtime)) return false;
    if(state_.mode==target) return true;
    try {
        LabState candidate=state_;
        if(fault==Fault::version) ++candidate.version;
        if(candidate.version!=1) return false;
        auto before=state_.pool.totals();
        auto resampled=state_.pool.convert(resolution(target));
        if(fault==Fault::memory) throw std::bad_alloc{};
        auto after=resampled.totals();
        if(!(std::abs(before.h-after.h)<1.e-9 && std::abs(before.q-after.q)<1.e-9)) return false;
        for(auto c:resampled.cells) if(!(c.h>0) || !std::isfinite(c.q)) return false;
        candidate.pool=std::move(resampled);
        candidate.mode=target;
        static_assert(std::is_nothrow_move_assignable_v<LabState>);
        state_=std::move(candidate);
        return true;
    } catch(const std::bad_alloc&){return false;}
}
Metrics measure(const scene::Snapshot& source,Mode mode){
    Lab lab(source,mode);
    lab.pause(false);
    const auto& s=lab.state();
    auto volume=s.pool.totals().h;
    Metrics result;
    Stopwatch timer;
    for(unsigned i=1;i<=240;++i){
        lab.advance();
        if(i==60 || i==120){
            double seconds=i/120.;
            result.max_drop_error=std::max(result.max_drop_error,std::abs(s.drop.position.y-(10-.5*g*seconds*seconds)));
        }
        result.max_length_error=std::max(result.max_length_error,std::abs(length(s.pendulum.position)-1));
        result.max_stretch=std::max(result.max_stretch,s.cloth.stretch());
        result.anchor_error=std::max(result.anchor_error,s.cloth.anchor_error());
        for(auto c:s.pool.cells) result.min_depth=std::min(result.min_depth,c.h);
        result.water_error=std::max(result.water_error,std::abs(s.pool.totals().h-volume)/volume);
    }
    result.elapsed_ms=timer.seconds()*1000;
    result.time_error=std::abs(s.impact_time-std::sqrt(2*1.73/g));
    result.impulse_error=std::abs(s.rigid.peak_impulse-2200*1.12*std::sqrt(2*g*1.73));
    result.events=s.events;result.control_events=s.control_events;
    return result;
}
std::string report(const scene::Snapshot& source){
    std::ostringstream out;
    out<<"mode,solver,dt_s,grid,ticks,drop_m,pendulum_m,cloth_strain,anchor_m,water_relative,min_depth_m,impact_time_s_error,impulse_Ns_error,events,control_events,wall_ms\n";
    for(auto mode:{realtime,precision}){
        auto m=measure(source,mode);
        out<<std::setprecision(12)<<(mode==realtime?"realtime":"precision")
            <<",rigid.ballistic.v1+pbd.v1+shallow.v1,"<<1./(120*Lab::substeps(mode))<<','<<Lab::resolution(mode)
            <<",240,"<<m.max_drop_error<<','<<m.max_length_error<<','<<m.max_stretch<<','<<m.anchor_error<<','
            <<m.water_error<<','<<m.min_depth<<','<<m.time_error<<','<<m.impulse_error<<','<<m.events<<','
            <<m.control_events<<','<<m.elapsed_ms<<'\n';
    }
    return out.str();
}
}
