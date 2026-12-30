#include "FlightSystems.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace ge::physics::avionics {
#if MAJOTO_HAS_WEATHER
namespace {
constexpr double rad=std::numbers::pi_v<double>/180.;
void check(bool ok){if(!ok)throw std::invalid_argument("Invalid flight equipment input");}
bool valid(double value,double max){return std::isfinite(value)&&std::abs(value)<=max;}
}
#endif
Supply bus(const FixedWing& f,bool transmitter){
    std::array<Generator,4> lines{};
    for(int i=0;i<f.engine_count();++i){
        const auto& e=f.engine(i+1);
        if(f.failed||f.starved()||e.offline)continue;
        // An operating gas generator reaches regulated speed even at idle.
        lines[i]={28.,.095+.002*std::abs(f.engine_arm(i+1)),19.+10.*e.spool};
    }
    return solve(lines,transmitter?.49:.21);
}
Power equipment(const FixedWing& f,bool selected,bool acConnected,bool txEnabled,SupplyModel model){
    Power out{};
#if MAJOTO_HAS_AC
    if(model==SupplyModel::installed){
        out.dc=bus(f,false);
        if(acConnected&&out.dc.online){
            // Independent regulated services. Opening the breaker leaves DC available.
            out.alternating=ac::solve({115.,400.,selected?(txEnabled?180.:540.):1800.,.018,0.,.9/out.dc.online,3});
        }
        out.available=selected&&out.dc.voltage>=22.&&out.alternating.phaseV>=105.;
        return out;
    }
#else
    (void)acConnected;(void)model;
#endif
    out.dc=bus(f,selected&&txEnabled);
    out.available=selected&&out.dc.voltage>=22.;
    return out;
}
#if MAJOTO_HAS_WEATHER
Sweep scan(Supply supply,bool selected,math::Vec3 pos,double heading,double seconds,
           double km,std::span<const Cloud> cells,double tilt,double drive){
    check(valid(km,500.)&&km>=1.&&valid(heading,1.e9)&&valid(seconds,1.e10)&&seconds>=0.&&
        valid(tilt,30.)&&valid(pos.x,1.e9)&&valid(pos.y,1.e6)&&valid(pos.z,1.e9)&&
        valid(supply.voltage,1.e4)&&supply.voltage>=0.);
    for(auto c:cells)check(valid(c.x,1.e9)&&valid(c.z,1.e9)&&valid(c.base,1.e6)&&
        valid(c.top,1.e6)&&c.top>c.base&&valid(c.radiusX,1.e6)&&valid(c.radiusZ,1.e6)&&
        c.radiusX>=1.&&c.radiusZ>=1.&&valid(c.strength,10.)&&c.strength>=0.);
    Sweep out{};out.supply=supply;out.km=km;out.time=seconds;
    out.carrier=radio::tune(9.4e9,selected&&supply.voltage>=22.?drive:0.);
    if(!selected||supply.voltage<22.)return out;
    out.powered=true;
    out.needle=60.-std::abs(std::fmod(seconds*48.,240.)-120.);
    if(drive==0.)return out;
    const double step=1000.*km/Sweep::gates;
    for(int i=0;i<Sweep::rays;++i){
        const double az=rad*(heading+Sweep::halfArc*(2.*i/(Sweep::rays-1)-1.));
        const double dx=std::sin(az)*std::cos(tilt*rad),dz=-std::cos(az)*std::cos(tilt*rad);
        double opticalDepth=0.;
        for(int j=0;j<Sweep::gates;++j){
            const double range=step*(j+.5),x=pos.x+range*dx,z=pos.z+range*dz;
            const double y=pos.y+range*std::sin(tilt*rad);
            double rain=0.;
            for(auto c:cells){
                const auto column=c.column(x,z);
                if(column<=0.)continue;
                const double height=std::clamp(1.+std::min(y-c.base,c.top-y)/(350.+range*.035),0.,1.);
                rain+=height*column;
            }
            // Range-compensated display with two-way attenuation through rain.
            if(rain<=0.)continue;
            const auto echo=radio::propagate(out.carrier,range,rain*std::exp(-2.*opticalDepth)/(1.+range*range/9.e9));
            const double strength=echo.magnitude();
            opticalDepth+=step*.000018*rain;
            out.echo[i][j]=float(std::min(1.,strength));
            if(strength>out.peak){out.peak=strength;out.peakEcho=echo;out.peakDelayUs=1.e6*echo.delayS;}
        }
    }
    return out;
}
// Same three training volumes as Witch Island's Squall.h, transformed
// from (north,east) to (east,-north) for the MAJOTO Y-up world.
std::array<Cloud,3> cells_at(double t){
    check(valid(t,1.e11)&&t>=0.);
    return {{
        {-6200+4200*std::sin(t/620),-6800-3200*std::sin(t/950),0.,6750.,2000.,2000.,1.},
        {42700+9200*std::sin(t/1050),-45200-7500*std::cos(t/810),0.,9400.,5100.,5100.,1.},
        {-71000+11500*std::cos(t/1750),-60400-8700*std::sin(t/1340),0.,10600.,6800.,6800.,1.}
    }};
}
Sweep weather(const FixedWing& f,bool selected,double seconds,double rangeKm,int tilt,int gain,bool acConnected,bool txEnabled,SupplyModel model,const RunwayRain* strip){
    check(tilt>=-15&&tilt<=15&&gain>=-3&&gain<=3);
    auto volumes=cells_at(seconds);
    const bool custom=strip&&strip->active();
    if(custom)volumes[0]=strip->cloud(seconds);
    const std::span<const Cloud> cells(volumes.data(),custom?1:volumes.size());
    const auto power=equipment(f,selected,acConnected,txEnabled,model);
    const double acScale=power.alternating.hz>0.?power.alternating.phaseV/115.:1.;
    auto out=scan(power.dc,power.available,f.position,f.heading,seconds,rangeKm,cells,tilt,
        txEnabled?std::clamp(acScale*power.dc.voltage/28.,0.,1.):0.);
    out.alternating=power.alternating;
    out.tilt=tilt;out.gain=gain;
    if(!out.powered||!txEnabled)return out;
    const double factor=std::pow(1.45,gain);
    for(auto& row:out.echo)for(float& v:row)v=float(std::clamp(factor*v,0.,1.));
    out.eta=forecast(f,seconds,strip);
    return out;
}
double forecast(const FixedWing& f,double seconds,const RunwayRain* strip){
    auto cells=cells_at(seconds);
    double eta=-1.;
    // Forecast swept cylinders separately from display gain and antenna tilt.
    auto next=cells_at(seconds+35.);
    const bool custom=strip&&strip->active();
    if(custom){cells[0]=strip->cloud(seconds);next[0]=strip->cloud(seconds+35.);}
    const auto v=f.velocity();
    for(size_t i=0;i<(custom?1:cells.size());++i){
        const auto& q=cells[i];
        const double x=f.position.x-q.x,z=f.position.z-q.z;
        const double dx=v.x-(next[i].x-q.x)/35.,dz=v.z-(next[i].z-q.z)/35.;
        const double a=dx*dx+dz*dz,b=x*dx+z*dz,c=x*x+z*z-(q.radiusX+850.)*(q.radiusX+850.);
        double enter=0.,exit=35.;
        if(a>1.e-8){
            if(b*b<a*c)continue;
            const double s=std::sqrt(b*b-a*c);
            enter=std::max(0.,(-b-s)/a);exit=std::min(exit,(-b+s)/a);
        }else if(c>0.)continue;
        if(custom){
            const double low=q.base-f.position.y;
            if(v.y>1.e-6)enter=std::max(enter,low/v.y);
            else if(v.y< -1.e-6)exit=std::min(exit,low/v.y);
            else if(low>0.)continue;
        }
        const double headroom=q.top+350.-f.position.y;
        if(v.y>1.e-6)exit=std::min(exit,headroom/v.y);
        else if(v.y< -1.e-6)enter=std::max(enter,headroom/v.y);
        else if(headroom<0.)continue;
        if(enter<=exit&&(eta<0.||enter<eta))eta=enter;
    }
    return eta;
}
#endif
}
