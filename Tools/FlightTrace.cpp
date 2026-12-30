#include "Physics/FixedWing.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace ge::physics;
constexpr std::array<std::string_view,27> cases{"pedal","bank","combined","crosswind",
    "left-out","right-out","centre-out","restore","split","corrected",
    "standard","light","full","forward","aft","transfer","reserve","section-roll","section-left","section-slow","section-flap","section-combo",
    "air-cruise","air-dry","air-wet","air-hot","air-cut"};
bool enabled(int type,std::string_view name){
    if(name.starts_with("section-") || name=="air-cruise")return true;
    if(name.starts_with("air-"))return interceptor(type);
    return type<2 && (name!="centre-out" || type==1);
}
constexpr double dt=1./120.;
struct Summary {double yaw{},beta{},bank{},pitch{};};

Summary run(int type,std::string_view name,bool emit){
    FixedWing jet,copy;
    const bool air=name.starts_with("air-"),high=air && name!="air-cruise",hot=name=="air-hot";
    const bool sections=name.starts_with("section-");
    const bool slow=name=="section-slow";
    const bool weight=std::find(loadNames.begin(),loadNames.end(),name)!=loadNames.end();
    const bool launch=weight && name!="transfer" && name!="reserve";
    const auto sheet=weight?load_preset(type,name):airframe(type).standard;
    if(air){
        jet.reset(type,{-27000.,hot?18000.:high?13000.:10000.,-24000.},311.43,
                  hot?(type==2?710.:855.):high?245.:230.,sheet);
        if(high){
            jet.set_lever(1,1.);jet.set_lever(2,1.);jet.select_engine(0);
            jet.arm_reheat(name!="air-dry");
            if(name=="air-cut"){jet.select_engine(1);jet.set_engine_out(1,true);}
        }
    }else if(launch)jet.reset(type,{1400.,0.,1400.},0.,0.,sheet);
    else jet.reset(type,{-27000.,5400.,-24000.},311.43,slow?110.:180.,sheet);
    if(name=="section-flap")jet.set_flap_mode(2);
    if(name=="section-combo")jet.set_flap_mode(1);
    if(slow)jet.pitch=interceptor(type)?21.:14.;
    if(name=="centre-out" && !type)throw std::invalid_argument("No centre engine on A320");
    const bool out=name=="left-out" || name=="right-out" || name=="centre-out" || name=="restore" || name=="corrected";
    const bool power=out || name=="split";
    const int station=name=="right-out"?jet.engine_count():name=="centre-out"?2:1;
    if(power)jet.select_engine(station);
    if(out)jet.set_engine_out(station,true);
    Summary max{};
    if(emit){std::cout<<std::setprecision(16)
        <<"tick,time_s,pedal_command,roll_command,pitch_command,pedal,roll_deg,pitch_deg,heading_deg,"
          "track_deg,alpha_deg,beta_deg,p_deg_s,q_deg_s,r_deg_s,airspeed_m_s,vx_m_s,vy_m_s,vz_m_s,"
          "east_m,height_m,south_m,wind_east_m_s";
        if(power || weight){
            std::cout<<",gross_n,windmill_n,net_n,engine_yaw_nm";
            for(int i=1;i<=jet.engine_count();++i)
                std::cout<<",lever_"<<i<<",spool_"<<i<<",windmill_"<<i<<",out_"<<i;
        }
        std::cout<<",mass_kg,cg_m,ixx,iyy,izz,centre_kg,wings_kg,used_kg,flow_kg_s,trim_cm,vr_m_s,grounded,starved,power_input";
        if(air)std::cout<<",static_pa,temp_k,density,sound_m_s,mach,q_pa,qc_pa,eas_m_s,cas_m_s,warning,"
                            "throttle,boost,heat,limited,ab1,ab2,gross_n,windmill_n,engine_yaw_nm,"
                            "available_n_per_engine";
        if(sections){
            std::cout<<",left_n,right_n,roll_nm,pitch_nm,yaw_nm,separated";
            for(char side:{'L','R'})for(int i=1;i<=WingLoads::count;++i)
                std::cout<<','<<side<<i<<"_alpha,"<<side<<i<<"_lift_n,"<<side<<i<<"_separation";
            std::cout<<",aileron,elevator,rudder,flaps,flap_n,control_nm,revs_1,revs_2,revs_3,revs_4";
            for(char side:{'L','R'})for(int i=1;i<=WingLoads::count;++i)
                std::cout<<','<<side<<i<<"_flap_n,"<<side<<i<<"_roll_n";
        }
        std::cout<<'\n';
    }
    double used=0.;
    double peakMach=0.,peakReheat=0.;bool limited=false;
    for(int tick=0;tick<=(high?10800:launch?7200:1440);++tick){
        FlightInput command{};
        if(tick>0){
            if(name=="restore" && tick==481){
                jet.set_engine_out(1,false);copy.set_engine_out(1,false);
            }
            if(name=="split" && tick<=150)command.power=1.;
            if(name=="corrected")command=jet.balance_thrust();
            if(name=="pedal")command.rudder=tick<=90?1.:tick>360&&tick<=450?-1.:0.;
            if(sections && name!="section-flap" && tick<=60)command.roll=name=="section-left"?-1.:1.;
            if(name=="bank")command.roll=tick<=60?1.:tick>180&&tick<=240?-1.:0.;
            if(name=="combined"){
                command.roll=tick<=96?.85:tick>270&&tick<=366?-.85:0.;
                command.pitch=tick>36&&tick<=168?.3:0.;
                command.rudder=tick>18&&tick<=90?-.65:0.;
            }
            if(name=="crosswind" && (tick==61||tick==541)){
                const auto before=jet.velocity();
                jet.update_wind(tick==61?10.:0.,0.);
                if(tick>64)copy.update_wind(tick==61?10.:0.,0.);
                if(ge::math::length(jet.velocity()-before)>1.e-9)throw std::runtime_error("Wind changed momentum");
            }
            if(launch)command.power=1.;
            jet.step(command,dt,0.,launch);
            if(tick>64)copy.step(command,dt,0.,launch);
        }
        if(tick==64)copy.decode(jet.encode());
        if(tick>=64 && tick%120==0 && copy.encode()!=jet.encode())throw std::runtime_error("Replay diverged");
        const auto v=jet.velocity();
        const auto m=jet.mass();
        if(jet.fuel_used()<used || std::abs(m.fuel()+jet.fuel_used()-sheet.fuel())>1.e-8 ||
           std::abs(m.cg)>.601 || m.ixx<=0. || m.iyy<=0. || m.izz<=0.)
            throw std::runtime_error("Invalid fuel or mass");
        used=jet.fuel_used();
        if(jet.failed || (jet.grounded && !launch) || !std::isfinite(ge::math::length(v)+jet.heading+jet.beta()+jet.bank+
                jet.pitch+jet.attack()+jet.roll_rate()+jet.pitch_rate()+jet.yaw_rate()))
            throw std::runtime_error("Invalid flight state");
        max.yaw=std::max(max.yaw,std::abs(jet.yaw_rate()));
        max.beta=std::max(max.beta,std::abs(jet.beta()));
        max.bank=std::max(max.bank,std::abs(jet.bank));
        max.pitch=std::max(max.pitch,std::abs(jet.pitch_rate()));
        AirData data{};
        if(air){
            data=jet.air_data();
            peakMach=std::max(peakMach,data.mach);
            peakReheat=std::max(peakReheat,jet.engine(2).reheat);
            limited|=jet.heat_limited();
            if(name=="air-cut" && jet.engine(1).reheat!=0.)throw std::runtime_error("Boost on failed engine");
        }
        if(emit){
            std::cout<<tick;
            for(double x:{tick*dt,command.rudder,command.roll,command.pitch,jet.pedal(),jet.bank,jet.pitch,
                          jet.heading,jet.track(),jet.attack(),jet.beta(),jet.roll_rate(),jet.pitch_rate(),jet.yaw_rate(),
                          jet.true_speed(),v.x,v.y,v.z,jet.position.x,jet.position.y,jet.position.z,jet.wind().x})
                std::cout<<','<<x;
            if(power || weight){
                const auto force=jet.propulsion();
                for(double x:{force.gross,force.drag,force.net(),force.yaw})std::cout<<','<<x;
                for(int stationId=1;stationId<=jet.engine_count();++stationId){
                    const auto& e=jet.engine(stationId);
                    std::cout<<','<<e.lever<<','<<e.spool<<','<<e.windmill<<','<<int(e.offline);
                }
            }
            for(double x:{m.kg,m.cg,m.ixx,m.iyy,m.izz,m.centre,m.wings,used,jet.fuel_flow(),
                          jet.balance_trim(),jet.rotation_speed(),double(jet.grounded),double(jet.starved()),command.power})
                std::cout<<','<<x;
            if(air){
                const auto p=jet.propulsion();
                for(auto x:{data.pressure,data.kelvin,data.density,data.sound,data.mach,data.dynamic,data.impact,
                            data.equivalent,data.calibrated,jet.speed_warning(),jet.throttle,double(jet.reheat_armed()),
                            jet.heat(),double(jet.heat_limited()),jet.engine(1).reheat,jet.engine(2).reheat,p.gross,p.drag,p.yaw,jet.available_thrust()})
                    std::cout<<','<<x;
            }
            if(sections){
                const auto w=jet.wing_loads();
                for(auto x:{w.leftLift,w.rightLift,w.roll,w.pitch,w.yaw,w.separated()})std::cout<<','<<x;
                for(const auto* side:{&w.left,&w.right})for(const auto& s:*side)
                    std::cout<<','<<s.alpha<<','<<s.lift<<','<<s.separation;
                const auto& c=jet.surfaces();
                for(double x:{c.aileron,c.elevator,c.rudder,jet.flaps,w.flapLift,w.controlRoll})std::cout<<','<<x;
                for(auto x:c.phase)std::cout<<','<<x;
                for(const auto* side:{&w.left,&w.right})for(const auto& s:*side)
                    std::cout<<','<<s.flapLift<<','<<s.rollLift;
            }
            std::cout<<'\n';
        }
    }
    if(air){
        if(!std::isfinite(peakMach) || peakMach<=.65 || jet.speed>=1049. ||
           ((name=="air-wet" || hot) && peakMach<1.25) || (hot && !limited) ||
           (high && name!="air-dry"?peakReheat<.98:peakReheat!=0.))
            throw std::runtime_error("Invalid propulsion or air-data response");
        if(!emit)std::cout<<"AIR "<<type<<" "<<name<<" peakMach="<<peakMach<<" peakReheat="<<peakReheat
            <<" limited="<<limited<<" final="<<jet.air_data().mach<<" h="<<jet.position.y<<" fuel="<<used<<'\n';
        return max;
    }
    if(sections){
        if(name=="section-flap" || name=="section-combo"){
            if(jet.flaps!=(name=="section-flap"?1.:.5) || jet.wing_loads().flapLift<=0.)
                throw std::runtime_error("Missing local high lift");
        }
        if(name!="section-flap" && max.bank<1.)throw std::runtime_error("Missing section response");
        return max;
    }
    if(weight){
        if((launch && (jet.grounded || jet.position.y<20.)) ||
           (name=="reserve" && (!jet.starved() || jet.propulsion().gross!=0.)) ||
           (name=="transfer" && (jet.mass().centre!=0. || jet.mass().wings>=sheet.wings)))
            throw std::runtime_error("Unexpected load response");
        return max;
    }
    if(power){
        if((name=="centre-out" && (max.yaw>1.e-8 || jet.propulsion().yaw!=0.)) ||
           (name=="corrected" && max.yaw>.02) ||
           (name=="left-out" && jet.propulsion().yaw>=0.) ||
           ((name=="right-out" || name=="split") && jet.propulsion().yaw<=0.) ||
           (name=="restore" && (jet.engine_out() || jet.engine(1).spool<.94*jet.engine(1).lever)))
            throw std::runtime_error("Propulsion response");
        return max;
    }
    if(max.yaw<.1 || (name=="pedal" && (max.yaw<3. || max.beta<1. || max.bank>2.)) ||
       (name=="bank" && max.bank<5.) || (name=="combined" && (max.bank<10. || max.pitch<1.)) ||
       (name=="crosswind" && max.beta<1.))throw std::runtime_error("Missing aircraft response");
    return max;
}
}
int main(int argc,char** argv)try{
    if(argc==2 && std::string_view(argv[1])=="--check"){
        for(int type=0;type<aircraftCount;++type)for(auto name:cases){
            if(!enabled(type,name))continue;
            const auto m=run(type,name,false);
            std::cout<<"PASS type="<<type<<" case="<<name<<" yaw="<<m.yaw<<" beta="<<m.beta
                     <<" bank="<<m.bank<<" pitch_rate="<<m.pitch<<" replay=ok\n";
        }
        return 0;
    }
    if(argc==5 && std::string_view(argv[1])=="--type" && std::string_view(argv[3])=="--case"){
        std::string_view type=argv[2],name=argv[4];
        const auto pos=std::find(aircraftNames.begin(),aircraftNames.end(),type);
        const int id=static_cast<int>(pos-aircraftNames.begin());
        if(id<aircraftCount && std::find(cases.begin(),cases.end(),name)!=cases.end() && enabled(id,name)){
            run(id,name,true);
            return std::cout?0:1;
        }
    }
    std::cerr<<"MAJOTOFlightTrace --check | --type a320|trident|su27|mig25|tu95 --case air-cruise|air-dry|air-wet|air-hot|air-cut|section-roll|section-left|section-slow|section-flap|section-combo|pedal|bank|combined|crosswind|left-out|right-out|centre-out|restore|split|corrected|standard|light|full|forward|aft|transfer|reserve\n";
    return 2;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
