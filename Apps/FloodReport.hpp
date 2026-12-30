#pragma once
#include "World/Flood.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>

namespace ge::app {
struct Schedule {
    unsigned changes{};
    world::Transfer worst;
    void record(const world::Flood& f){
        ++changes;
        auto& x=f.transfer();
        worst.ms=std::max(worst.ms,x.ms);worst.grid_bytes=std::max(worst.grid_bytes,x.grid_bytes);
        worst.volume=std::max(worst.volume,x.volume);worst.momentum=std::max(worst.momentum,x.momentum);
        worst.terrain=std::max(worst.terrain,x.terrain);
    }
};
inline void flood_report(const assets::Package& project,const std::filesystem::path& trace){
    using namespace world;
    using namespace physics;
    using Clock=std::chrono::steady_clock;
    std::ofstream detail;
    if(!trace.empty()){
        detail.open(trace);if(!detail) throw std::runtime_error("trace creation failed");
        detail<<std::setprecision(14)<<"divert,run,tick,time_s,mode,opening,breach_tick,arrival_tick,fracture_tick,up_m3,near_m3,far_m3,side_m3,depth_m,level_m,inundated_m2,force_N,impulse_Ns,damage,scour_m,entrained_m3,settled_m3,suspended_m3,fragments,events,alarms,closed,water_error,zone_error_m3,mud_error_m3,momentum_error_Ns,exchange_error_Ns,transfer_ms,gate_sediment_m3,seam_sediment_m3,soil_zone_error_m3,near_soil_m3,far_soil_m3,depth_count,depth_current,depth_longest,depth_first,depth_peak_m\n";
    }
    std::cout<<std::setprecision(14)<<"divert,run,breach_s,arrival_s,fracture_s,peak_depth_m,peak_level_m,peak_area_m2,peak_force_N,impulse_Ns,damage,up_m3,near_m3,far_m3,side_m3,scour_m,eroded_m3,settled_m3,fragments,events,alarms,water_drift,zone_error_m3,mud_error_m3,momentum_error_Ns,coupling_error_Ns,sim_ms,switches,max_switch_ms,grid_peak_bytes,conversion_m3,conversion_m4s,conversion_bed_m3,soil_zone_error_m3,seam_sediment_m3\n";
    for(bool cut:{false,true}) for(int run=0;run<3;++run){
        std::string label=run==0?"realtime":run==1?"precision":"mixed";
        Flood f(project,cut,run==1?Mode::precision:Mode::realtime);
        Schedule schedule;
        FloodBudget max;
        double ms=0;
        auto& s=f.state();auto& m=f.frame();
        if(run==2) f.schedule();
        f.pause(false);
        while(true){
            auto b=f.check();
            max.relative_water=std::max(max.relative_water,b.relative_water);
            max.zone=std::max(max.zone,b.zone);max.mud=std::max(max.mud,b.mud);
            max.momentum=std::max(max.momentum,b.momentum);max.coupling=std::max(max.coupling,b.coupling);
            max.soil_zone=std::max(max.soil_zone,b.soil_zone);
            if(!b.valid() || m.minimum<0) throw std::runtime_error("flood numerical budget exceeded");
            bool transfer=run==2 && (s.tick==240 || (s.fracture && s.fracture+12==s.tick));
            if(transfer){
                if(f.mode()!=(s.tick==240?Mode::precision:Mode::realtime) || !f.scheduled())
                    throw std::runtime_error("missed mixed trial transition");
                schedule.record(f);ms-=f.transfer().ms;
            }
            if(detail.is_open()){
                detail<<cut<<','<<label<<','<<s.tick<<','<<s.tick/120.<<','<<(f.mode()==Mode::precision?"precision":"realtime")
                    <<','<<f.gate()<<','<<s.breach<<','<<s.arrival<<','<<s.fracture<<','<<m.volume[0]<<','<<m.volume[1]<<','<<m.volume[2]<<','<<m.bypass
                    <<','<<m.depth<<','<<m.level<<','<<m.area<<','<<s.force<<','<<s.bridge_impulse<<','<<f.damage()<<','<<m.scour
                    <<','<<s.balance.removed<<','<<s.balance.settled<<','<<m.s<<','<<s.debris.size()<<','<<s.events<<','<<f.alarms()
                    <<','<<s.road<<','<<b.relative_water<<','<<b.zone<<','<<b.mud<<','<<b.momentum<<','<<b.coupling<<','<<(transfer?f.transfer().ms:0)<<','<<s.balance.gate_sediment<<','<<s.balance.seam_sediment<<','<<b.soil_zone<<','<<m.soil[1]<<','<<m.soil[2]
                    <<','<<f.depth_time().total<<','<<f.depth_time().run<<','<<f.depth_time().longest
                    <<','<<f.depth_time().first<<','<<f.depth_time().peak<<'\n';
            }
            if(s.tick>=Flood::duration) break;
            auto start=Clock::now();
            if(!f.advance()) throw std::runtime_error("unexpected pause");
            ms+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        }
        auto& t=schedule.worst;
        auto time=[](unsigned tick){return tick?tick/120.:-1.;};
        std::cout<<cut<<','<<label<<','<<time(s.breach)<<','<<time(s.arrival)<<','<<time(s.fracture)<<','<<s.max_depth<<','<<s.max_level<<','<<s.max_area
            <<','<<s.max_force<<','<<s.bridge_impulse<<','<<f.damage()<<','<<m.volume[0]<<','<<m.volume[1]<<','<<m.volume[2]<<','<<m.bypass
            <<','<<m.scour<<','<<s.balance.removed<<','<<s.balance.settled<<','<<s.debris.size()<<','<<s.events<<','<<f.alarms()
            <<','<<max.relative_water<<','<<max.zone<<','<<max.mud<<','<<max.momentum<<','<<max.coupling<<','<<ms<<','<<schedule.changes
            <<','<<t.ms<<','<<std::max(f.grid().bytes(),t.grid_bytes)<<','<<t.volume<<','<<t.momentum<<','<<t.terrain<<','<<max.soil_zone<<','<<s.balance.seam_sediment<<std::endl;
    }
    if(detail.is_open()){detail.close();if(!detail) throw std::runtime_error("trace write failed");}
}
}
