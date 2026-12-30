#include "Physics/FlightSound.hpp"
#include "Physics/MeasuredWings.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace fs=std::filesystem;
using namespace ge::physics;
using ge::audio::MotorMixer;
namespace {
constexpr int hz=120,block=MotorMixer::rate/hz,steps=9*hz;
static_assert(block*hz==MotorMixer::rate);
void check(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
void header(std::ofstream& file){
    auto le=[&](unsigned x,int n){for(int i=0;i<n;++i)file.put(char(x>>(8*i)));};
    constexpr unsigned bytes=steps*block*4;
    file.write("RIFF",4);le(bytes+36,4);file.write("WAVEfmt ",8);
    le(16,4);le(1,2);le(2,2);le(MotorMixer::rate,4);le(MotorMixer::rate*4,4);le(4,2);le(16,2);
    file.write("data",4);le(bytes,4);
}
void measure(int type,const fs::path& output){
    FixedWing initial;
    initial.reset(type,{0.,5400.,0.},0.,180.);
    const std::string id(shape::aircraft[type].id);
    const auto level=initial.wing_loads();
    check(level.leftLift==level.rightLift&&level.roll==0.&&level.separated()==0.,"neutral balance");
    auto left=initial,right=initial;
    left.step({0.,0.,-1.},1./hz,0.,false);
    right.step({0.,0.,1.},1./hz,0.,false);
    auto l=left.wing_loads(),r=right.wing_loads();
    check(r.leftLift>r.rightLift&&l.leftLift<l.rightLift&&r.roll>0.&&l.roll<0.&&
          std::abs(l.rightLift-r.leftLift)<.0001&&left.surfaces().aileron<0.&&right.surfaces().aileron>0.,"aileron");
    double onset=0.,peak=0.;
    for(int a=50;a<=270;++a){
        auto probe=initial;probe.pitch=a*.1;
        auto loss=probe.wing_loads().separated();
        check(loss+.000001>=peak,"stall trend");
        if(!onset&&loss>0.&&loss<1.)onset=probe.pitch;
        peak=loss;
    }
    check(onset>0.&&peak>.5,"partial separation");
    std::cout<<id<<" neutral_N="<<level.leftLift<<" left_N="<<r.leftLift<<" right_N="<<r.rightLift
             <<" roll_Nm="<<r.roll<<" separation_deg="<<onset<<" peak="<<peak<<"\n";
    for(int station=1;station<=initial.engine_count();++station){
        FixedWing plane=initial;
        MotorMixer mixer;
        std::array<int16_t,2*block> pcm{};
        std::ofstream csv,wav;
        if(!output.empty()){
            const auto file=id+"-"+std::to_string(station);
            csv.exceptions(std::ios::badbit|std::ios::failbit);wav.exceptions(std::ios::badbit|std::ios::failbit);
            csv.open(output/(file+".csv"));
            csv<<"tick,pcm_start,online,spool,windmill,thrust_N,yaw_Nm,yaw_deg_s,pan,rms\n"<<std::setprecision(13);
            wav.open(output/(file+".wav"),std::ios::binary);header(wav);
        }
        double gross=0.,cutGross=0.,yaw=0.,atCut=0.,low=0.,end=0.,sum=0.;
        for(int tick=0;tick<steps;++tick){
            if(tick==hz)plane.set_engine_out(station,true);
            if(tick==4*hz)plane.set_engine_out(station,false);
            plane.step({},1./hz,0.,false);
            check(!plane.failed,"flight");
            const auto sound=ge::audio::listen(plane,false);
            const auto& e=plane.engine(station);
            const auto voice=sound.engine[station-1];
            const auto thrust=plane.propulsion();
            check(voice.running==(tick<hz||tick>=4*hz)&&e.offline!=voice.running&&voice.spool==e.spool&&
                  voice.flow==e.windmill&&voice.boost==e.reheat,"motor/sound event skew");
            mixer.render(sound,pcm);
            double energy=0.;
            for(auto frame:pcm)energy+=double(frame)*frame;
            sum+=energy;
            if(!output.empty()){
                wav.write(reinterpret_cast<const char*>(pcm.data()),sizeof(pcm));
                csv<<tick<<','<<tick*block<<','<<voice.running<<','<<e.spool<<','<<e.windmill<<','
                   <<thrust.gross<<','<<thrust.yaw<<','<<plane.yaw_rate()<<','<<voice.pan<<','
                   <<std::sqrt(energy/pcm.size())<<'\n';
            }
            if(tick==hz-1){gross=thrust.gross;atCut=e.spool;}
            if(tick==4*hz-1){cutGross=thrust.gross;yaw=thrust.yaw;low=e.spool;}
            end=e.spool;
        }
        check(sum>0.&&low<atCut&&end>low&&gross>cutGross&&plane.propulsion().gross>cutGross,"cut recovery");
        const auto arm=plane.engine_arm(station);
        check(arm==0.?yaw==0.:yaw*arm>0.,"asymmetric yaw");
        check(arm==0.||std::abs(plane.propulsion().yaw)<std::abs(yaw),"yaw recovers");
        if(!output.empty()){wav.close();csv.close();}
        std::cout<<"PASS "<<id<<" station="<<station<<" gross_N="<<gross<<" cut_N="<<cutGross
                 <<" restored_N="<<plane.propulsion().gross<<" yaw_Nm="<<yaw<<" recovered_Nm="<<plane.propulsion().yaw
                 <<" sound_frames="<<steps*block<<" cut_frame="<<hz*block<<" restart_frame="<<4*hz*block<<"\n";
    }
}
}
int main(int argc,char** argv)try{
    fs::path out;
    if(argc>2)return 2;
    if(argc==2){out=argv[1];check(fs::create_directory(out),"new output directory required");}
    for(int i=0;i<aircraftCount;++i)measure(i,out);
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
