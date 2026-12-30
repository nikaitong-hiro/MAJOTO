#pragma once
#include "FixedWing.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace ge::physics {
namespace avionics {
struct Cloud {
    double x,z,base,top,radiusX,radiusZ,strength;
    double column(double east,double south)const{
        const double u=(east-x)/radiusX,v=(south-z)/radiusZ;
        const double envelope=1.-u*u-v*v;
        if(envelope<=0.)return 0.;
        return std::max(0.,envelope+.14*std::sin(9.*u)*std::cos(13.*v)+.10*std::sin(32.*u+16.*v))*strength;
    }
};
}
// Local, level test strip. All coordinates in metres, wind in m/s, film in
// mm, cumulative volume in m³. This is a synthetic exercise, not flight data.
class RunwayRain {
public:
    static constexpr int nx=22,nz=64,rate=120;
    static constexpr double width=66.,length=3200.,dx=width/nx,dz=length/nz;
    static constexpr double volumePerMM=dx*dz*.001;
    struct Reading { math::Vec3 wind; double celsius,rainMMh,cover; };
    struct Budget { double rainfall{},outlet{},evaporation{}; };
    RunwayRain()=default;
    RunwayRain(math::Vec3 centre,bool elevated,bool drain):
        origin(centre),virga(elevated),open(drain),film(nx*nz,0.),channels(2*nz,0.){}
    bool active()const{return !film.empty();}
    bool elevated()const{return virga;}
    bool draining()const{return open;}
    void sluice(bool on){open=on;}
    auto tick()const{return ticks;}
    double seconds()const{return double(ticks)/rate;}
    const Budget& budget()const{return water;}
    double inChannels()const{
        double total=0.;
        for(double m3:channels)total+=m3;
        return total;
    }
    double channelDepth(int row,bool east)const{
        return active()?channels.at(row+int(east)*nz)/(.55*dz):0.;
    }
    double stored()const{
        double sum=0.;
        for(double d:film)sum+=d;
        return sum*volumePerMM;
    }
    double balance()const{return water.rainfall-water.evaporation-water.outlet-stored()-inChannels();}
    avionics::Cloud cloud(double t)const{
        return {origin.x-190.+380.*std::sin(t/240.),origin.z+520.+600.*std::sin(t/360.),
                origin.y+(virga?480.:0.),origin.y+3900.,3950.,3950.,1.};
    }
    Reading sample(math::Vec3 p)const{
        const auto c=cloud(seconds());
        const double density=c.column(p.x,p.z);
        const double h=std::clamp((p.y-origin.y)/900.,0.,1.);
        const auto coverage=std::clamp(1.36*density,0.,1.);
        const double air=AirData::sample(std::clamp(p.y,0.,18000.),0.).kelvin-273.15;
        const double fall=p.y>=c.base&&p.y<=c.top?density*150.:0.;
        const double drift=seconds();
        return {{coverage*(1.7*std::cos(drift/240.)+.85*h+.17*std::sin(drift*.37)),
                 0.,coverage*(1.8*std::cos(drift/360.)+.42*h+.21*std::sin(drift*.21))},
                 air,fall,.42+.54*coverage};
    }
    double depth(math::Vec3 p)const{
        if(!active()||std::abs(p.x-origin.x)>width*.5||std::abs(p.z-origin.z)>length*.5)return 0.;
        const double x=std::clamp((p.x-origin.x)/dx+(nx-1)*.5,0.,double(nx-1));
        const double z=std::clamp((p.z-origin.z)/dz+(nz-1)*.5,0.,double(nz-1));
        int a=int(x),b=int(z);
        const auto row=[&](int j){
            return std::lerp(film[j*nx+a],film[j*nx+std::min(a+1,nx-1)],x-a);
        };
        return std::lerp(row(b),row(std::min(b+1,nz-1)),z-b);
    }
    void step(){
        if(active()&&++ticks%30==0)route();
    }
    void advance(double dt){
        if(!active())return;
        if(!std::isfinite(dt)||dt<0.||dt>180.)throw std::invalid_argument("invalid rain time");
        const auto elapsed=dt*rate+carry;
        auto count=int(elapsed+1.e-10);
        carry=std::max(0.,elapsed-count);
        while(count-->0)step();
    }
    std::string save()const{
        if(!active())return {};
        std::ostringstream out;
        out<<std::setprecision(17)<<ticks<<' '<<carry<<' '<<virga<<' '<<open<<' '
           <<water.rainfall<<' '<<water.outlet<<' '<<water.evaporation;
        for(double d:film)out<<' '<<d;
        for(double m3:channels)out<<' '<<m3;
        return out.str();
    }
    static RunwayRain load(math::Vec3 centre,const std::string& text){
        std::istringstream in(text);
        RunwayRain r(centre,false,false);
        auto& b=r.water;
        in>>r.ticks>>r.carry>>r.virga>>r.open>>b.rainfall>>b.outlet>>b.evaporation;
        const auto valid=[](double d){return std::isfinite(d)&&d>=0.;};
        for(auto& d:r.film)if(!(in>>d)||!valid(d)||d>1.e6)throw std::runtime_error("bad film");
        for(auto& m3:r.channels)if(!(in>>m3)||!valid(m3)||m3>10000.)throw std::runtime_error("bad channel");
        if(r.ticks>1000000000000ULL||!valid(r.carry)||r.carry>=1.||
           !valid(b.rainfall)||!valid(b.outlet)||!valid(b.evaporation)||
           b.rainfall>r.seconds()*width*length*.20/3600.+1.e-8||
           (r.virga&&b.rainfall!=0.)||std::abs(r.balance())>1.e-8+1.e-9*b.rainfall||
           text!=r.save())throw std::runtime_error("bad runway water budget");
        return r;
    }
private:
    math::Vec3 origin{};
    bool virga{},open{};
    std::uint64_t ticks{};
    double carry{};
    Budget water;
    std::vector<double> film,channels;
    // Simultaneous pairwise transfers of water, limited to 1/4 of each
    // donor's film per face. Effective grade includes small depressions.
    static double bed(int x,int z){
        return -.37*std::abs(x-(nx-1)*.5)+.28*std::cos(z*.85+x*.73)+.12*std::cos(z*.21-x*1.68);
    }
    void route(){
        if(virga)return;
        constexpr double dt=.25;
        const auto c=cloud(seconds());
        const auto air=sample(origin);
        const double drying=.15+.032*std::max(0.,air.celsius)+.06*std::hypot(air.wind.x,air.wind.z);
        std::array<double,nx*nz> delta{};
        double rain=0.,dry=0.;
        for(int z=0;z<nz;++z)for(int x=0;x<nx;++x){
            double& d=film[z*nx+x];
            const double wet=c.column(origin.x+(x-(nx-1)*.5)*dx,origin.z+(z-(nz-1)*.5)*dz)*150.*dt/3600.;
            d+=wet;rain+=wet;
            const auto evap=std::min(d,drying*dt/3600.);
            d-=evap;dry+=evap;
        }
        for(int z=0;z<nz;++z)for(int x=0;x<nx;++x){
            const int a=z*nx+x;
            const auto edge=[&](int i,int j,double scale){
                int b=j*nx+i;
                double q=scale*dt*(film[a]+bed(x,z)-film[b]-bed(i,j));
                q=std::clamp(q,-.25*film[b],.25*film[a]);
                delta[a]-=q;delta[b]+=q;
            };
            if(x+1<nx)edge(x+1,z,.32);
            if(z+1<nz)edge(x,z+1,.026);
        }
        for(int i=0;i<nx*nz;++i){
            auto& d=film[i];
            d=std::max(0.,d+delta[i]);
            // Two edge collectors and shallow distributed surface grooves.
            const bool edge=i%nx==0||i%nx==nx-1;
            const double flow=open?std::min(d,(edge?.8:.105)*dt*d):0.;
            d-=flow;
            channels[i/nx+(i%nx>=nx/2?nz:0)]+=flow*volumePerMM;
        }
        water.rainfall+=rain*volumePerMM;
        water.evaporation+=dry*volumePerMM;
        // Each 55 cm channel leads north. A sump every 400 m discharges
        // into the receiving network, plus a free overflow over the lip.
        for(int j=0;j<2*nz;++j){
            auto& v=channels[j];
            const bool sump=(j%8==0);
            const double downstream=sump?std::min(v,.35*dt):v*(1.9*dt/dz);
            v-=downstream;
            if(sump)water.outlet+=downstream;
            else channels[j-1]+=downstream;
            const double overflow=std::max(0.,v-.55*.18*dz);
            v-=overflow;water.outlet+=overflow;
        }
    }
};
}
