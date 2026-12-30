#include "FlightSound.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <numbers>
#include <stdexcept>

namespace ge::audio {
namespace {
struct Voice {double idle,high,blade,rumble,hiss;};
// Distinct game sound design, not shaft speed specifications.
constexpr Voice sound[]={{40.,128.,18.,.52,.63},{49.,134.,14.,.76,.55},
    {55.,183.,11.,.89,.95},{43.,151.,9.,1.05,1.01},{22.,47.,4.,.90,.34}};
constexpr double tau=2.*std::numbers::pi;
double cycle(double& t,double hz){
    t+=hz/MotorMixer::rate;t-=std::floor(t);return std::sin(t*tau);
}
struct Wave {
    std::vector<unsigned char> raw;
    explicit Wave(const std::filesystem::path& p){
        std::ifstream file(p,std::ios::binary|std::ios::ate);
        auto n=file.tellg();
        if(n<44 || n>8*1024*1024)throw std::runtime_error("Unsupported audio file");
        raw.resize(size_t(n));file.seekg(0);
        if(!file.read(reinterpret_cast<char*>(raw.data()),n))throw std::runtime_error("Audio read");
    }
    unsigned word(size_t i)const{return unsigned(raw.at(i))|(unsigned(raw.at(i+1))<<8);}
    unsigned read(size_t i)const{return word(i)|(word(i+2)<<16);}
    double load(std::vector<float>& mono)const{
        if(read(0)!=0x46464952 || read(8)!=0x45564157 || read(4)!=raw.size()-8)throw std::runtime_error("RIFF length");
        unsigned channels=0,rate=0;
        for(size_t i=12;i+8<=raw.size();){
            auto id=read(i),n=read(i+4);i+=8;
            if(n>raw.size()-i)break;
            if(id==0x20746d66 && n>=16 && word(i)==1 && word(i+14)==16){
                channels=word(i+2);rate=read(i+4);
            }else if(id==0x61746164 && (channels==1||channels==2) && rate>=8000&&rate<=96000 &&
                     n%(2*channels)==0 && n>2048){
                double energy=0.;
                for(size_t j=i;j<i+n;j+=2*channels){
                    double v=0.;
                    for(unsigned k=0;k<channels;++k)v+=static_cast<std::int16_t>(word(j+2*k))/(32768.*channels);
                    mono.push_back(float(v));energy+=v*v;
                }
                if(energy<.000001)break;
                const double gain=std::min(8.,.115*std::sqrt(double(mono.size())/energy));
                for(auto& v:mono)v=float(gain*v);
                return rate;
            }
            i+=n+(n&1);
        }
        throw std::runtime_error("Unsupported PCM layout");
    }
};
}
Listening listen(const physics::FixedWing& f,bool cabin,double rightAxis,bool mute){
    Listening s{f.type(),f.engine_count()};
    s.cabin=cabin;s.muted=mute||f.failed;s.speed=f.true_speed();
    const auto width=std::max(1.,std::abs(f.engine_arm(1)));
    for(int i=0;i<s.count;++i){
        const auto& e=f.engine(i+1);
        s.engine[i]={e.spool,e.reheat,e.windmill,std::clamp(f.engine_arm(i+1)/width*rightAxis,-1.,1.),
                     !e.offline&&!f.starved()&&!f.failed};
    }
    return s;
}
bool MotorMixer::load_spey(const std::filesystem::path& dir){
    // Decode into a private bank first. Never write to the user's original library.
    decltype(spey_) bank;
    try{
        for(int i=0;i<3;++i)for(int j=0;j<4;++j){
            std::string name=j>=2?"Spey511_":"xSpey511_";
            name+=(j%2?"roar_":"idle_")+std::to_string(1+i)+(j>=2?"_fd.wav":".wav");
            auto& clip=bank[i][j];
            clip.rate=Wave(dir/name).load(clip.mono);
        }
    }catch(const std::exception&){return false;}
    spey_=std::move(bank);samples_=true;return true;
}
bool MotorMixer::load_jet(int type,const std::array<std::filesystem::path,9>& paths){
    if(type!=2&&type!=3)return false;
    JetLoops bank;
    try{
        for(size_t i=0;i<paths.size();++i){
            auto& clip=bank.clips[i];
            clip.rate=Wave(paths[i]).load(clip.mono);
        }
    }catch(const std::exception&){return false;}
    bank.ready=true;jets_[type]=std::move(bank);
    if(last_==type)last_=-1;
    return true;
}
double MotorMixer::Clip::next(double& phase,double speed)const{
    const double n=double(mono.size()),fade=std::min(512.,n*.1);
    phase+=speed*rate/MotorMixer::rate;
    if(phase>=n)phase=fade+std::fmod(phase-n,n-fade);
    auto sample=[&](double p){
        size_t j=size_t(p);return std::lerp(double(mono[j]),double(mono[std::min(j+1,mono.size()-1)]),p-double(j));
    };
    if(phase<n-fade)return sample(phase);
    return std::lerp(sample(phase),sample(phase-(n-fade)),(phase-(n-fade))/fade);
}
void MotorMixer::render(const Listening& s,std::span<std::int16_t> pcm){
    if(s.type<0||s.type>=5||s.count!=physics::station_count(s.type)||pcm.size()%2||
       !(s.rain>=0.&&s.rain<=1.)||!std::isfinite(s.speed)||s.speed<0.)throw std::invalid_argument("Invalid sound scene");
    for(int i=0;i<s.count;++i){
        const auto& e=s.engine[i];
        if(!(e.spool>=0.&&e.spool<=1.&&e.boost>=0.&&e.boost<=1.&&e.flow>=0.&&e.flow<=1.&&
             std::abs(e.pan)<=1.))throw std::invalid_argument("Invalid engine mix");
    }
    if(last_!=s.type){
        last_=s.type;voices_={};filters_={};master_=0.;cabin_=s.cabin?1.:0.;
        for(int i=0;i<4;++i){
            auto& m=voices_[i];m.seed=0x48531u+99017u*i;m.spin=.171*i;m.whine=.4*i;
        }
    }
    const auto& profile=sound[s.type];
    for(size_t j=0;j<pcm.size();j+=2){
        cabin_+=((s.cabin?1.:0.)-cabin_)*.00032;
        master_+=((s.muted?0.:1.)-master_)*.002;
        std::array<double,2> stereo{};
        for(int i=0;i<s.count;++i){
            auto& m=voices_[i];const auto& e=s.engine[i];
            m.flame+=((e.running?1.:0.)-m.flame)*.00048;
            m.thrust+=(e.spool-m.thrust)*.00075;
            m.boost+=(e.boost-m.boost)*.00046;
            m.pan+=(e.pan-m.pan)*.001;
            m.wind+=(e.flow*std::min(1.,s.speed/220.)-m.wind)*.00051;
            const double n=std::sqrt(m.thrust);
            double hz=(profile.idle+(profile.high-profile.idle)*n)*(1.+.0023*i);
            m.seed^=m.seed<<13;m.seed^=m.seed>>17;m.seed^=m.seed<<5;
            const double noise=double(m.seed)/2147483648.-1.;
            m.low+=(noise-m.low)*(.028+.016*n);
            m.pressure+=(m.low-m.pressure)*.048;
            const double hum=cycle(m.spin,hz),blade=cycle(m.whine,hz*profile.blade);
            double v;
            const auto& loops=jets_[s.type];
            if(loops.ready){
                auto layer=[&](int stage){
                    const double pitch=(.94+.075*n)*(1.+.003*i);
                    const double outer=loops.clips[stage].next(m.pos[stage],pitch);
                    const double inner=loops.clips[stage+3+3*i].next(m.pos[stage+3],pitch);
                    return std::lerp(outer,inner,cabin_);
                };
                const double idle=layer(0),dry=layer(1),wet=layer(2);
                const double drive=m.thrust*m.thrust*(3.-2.*m.thrust);
                v=std::lerp(std::lerp(idle,dry,drive),wet,m.boost)*(.47+.70*n+.41*m.boost);
            }else if(s.type==1&&samples_){
                auto play=[&](int jx){return spey_[i][jx].next(m.pos[jx],.90+.16*n);};
                const double a=play(0),b=play(1),c=play(2),d=play(3);
                v=std::lerp(std::lerp(a,b,n),std::lerp(c,d,n),cabin_)*(.42+1.1*n);
            }else{
                const double jet=profile.rumble*(m.pressure*1.25+.040*hum)+profile.hiss*(.22*m.low+.032*noise+.013*blade);
                const double prop=.087*hum+.040*std::sin(m.spin*tau*2.01)+.016*blade+.12*m.low;
                v=(s.type==4?prop:jet)*(.34+1.05*n);
            }
            v=v*m.flame+.06*m.wind*m.low+(loops.ready?.08:.82)*m.boost*(1.2*m.pressure+.25*m.low+.11*noise);
            const double side=m.pan*(.64-.40*cabin_);
            stereo[0]+=v*std::sqrt(1.-side);stereo[1]+=v*std::sqrt(1.+side);
        }
        for(int channel=0;channel<2;++channel){
            dropSeed_=1664525u*dropSeed_+1013904223u;
            shower_+=(s.rain-shower_)*.00032;
            stereo[channel]+=(double(dropSeed_>>8)/8388608.-1.)*.046*shower_;
            auto& lp=filters_[channel];lp+=.12*(stereo[channel]-lp);
            const double x=master_*std::lerp(stereo[channel],lp*.66,cabin_)/std::sqrt(double(s.count));
            pcm[j+channel]=std::int16_t(std::lround(30000.*x/(1.+std::abs(x))));
        }
    }
}
}
