#include "World/Isotopes.hpp"
#include "World/WorldTime.hpp"
#include "Platform/Platform.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <span>
#include <sstream>
#include <stdexcept>

namespace ge::world {
namespace {
using Mode=physics::Mode;
constexpr bool valid(Mode mode){return mode==Mode::precision || mode==Mode::realtime;}
bool distance_ok(double d){return d>=2 && d<=12;}
void check(bool ok){if(!ok) throw std::invalid_argument("invalid isotope trial or time");}
constexpr auto half_tick=std::uint64_t(IsotopeLab::hz*nuc::parent_half);
double seconds_of(std::uint64_t tick){return double(tick)/IsotopeLab::hz;}
nuc::Energy at(const IsotopeState& s){
    auto result=s.epoch_energy;
    nuc::advance(result,s.settings,seconds_of(s.tick-s.epoch_tick),s.mode);
    return result;
}
void validate_energy(nuc::Energy e,std::uint64_t tick){
    const double top=seconds_of(tick)*100.;
    check(e.supplied>=0 && e.supplied<=top+1.e-9*(1+top));
    check(e.heat>=0 && e.heat<=62.500001 && e.delayed>=0 && e.delayed<=45.714287);
    check(e.generated>=0 && e.rejected>=0 && e.generated<=seconds_of(tick)*42.+1.e-8*(1+top));
    check(std::abs(nuc::balance(e))<1.e-9*(1.+e.supplied));
    if(!tick) check(e==nuc::Energy{});
}
// Integer mixing gives each sample two independent, random-access lifetimes.
// No PRNG cursor to rewind on save/load, LOD hand-off or mode changes.
double uniform(std::uint32_t seed,unsigned slot){
    std::uint32_t n=seed+0x9e3779b9u*(slot+1);
    n=(n^(n>>16))*0x7feb352du;n=(n^(n>>15))*0x846ca68bu;n^=n>>16;
    return (double(n)+.5)/4294967296.;
}
unsigned checksum(std::string_view s){
    unsigned n=2166136261u;
    for(unsigned char c:s)n=(n^c)*16777619u;
    return n;
}
}
IsotopeLab::IsotopeLab(Mode mode,std::uint32_t seed){
    check(valid(mode));s_.mode=mode;s_.seed=seed;
}
void IsotopeLab::pause(bool value){paused_=value || s_.clock>=limit;}
bool IsotopeLab::change(Mode target){
    if(!paused_ || !valid(target)) return false;
    s_.mode=target;return true;
}
bool IsotopeLab::setup(nuc::Settings next){
    if(!paused_ || !distance_ok(next.distance)) return false;
    if(s_.settings.online!=next.online || s_.settings.cooling!=next.cooling){
        s_.epoch_tick=s_.tick;s_.epoch_energy=s_.energy;
    }
    s_.settings=next;return true;
}
bool IsotopeLab::rules(logic::Policy next){
    if(!paused_) return false;
    s_.policy=next;return true;
}
void IsotopeLab::advance_to(std::uint64_t target,bool remote,bool offline){
    check(target<=limit);
    auto window=time_window(s_.clock,target,s_.policy,offline?TimeSource::offline:
        (remote?TimeSource::remote:TimeSource::present));
    auto next=s_;
    next.clock=window.cursor;
    if(window.elapsed){
        next.tick+=window.elapsed;
        next.material=nuc::evolve({},seconds_of(next.tick));
        next.energy=at(next);
        validate_energy(next.energy,next.tick);
        next.events=unsigned(next.tick>=half_tick);
    }
    if(next.events>s_.events && !remote && !offline) ++alerts_;
    s_=next;
    if(s_.clock==limit) paused_=true;
}
void IsotopeLab::advance(std::uint64_t ticks){
    if(paused_) return;
    check(ticks<=limit-s_.clock);
    advance_to(s_.clock+ticks,false,false);
}
void IsotopeLab::catch_up(std::uint64_t target,bool offline){
    if(!paused_) throw std::logic_error("pause before advancing a background trial");
    advance_to(target,true,offline);
}
Sample IsotopeLab::sample(unsigned index) const{
    if(index>=size) throw std::out_of_range("nucleus index");
    const double first=-nuc::parent_half*std::log2(uniform(s_.seed,2*index));
    const double second=first-nuc::daughter_half*std::log2(uniform(s_.seed,2*index+1));
    return {first,second,unsigned(seconds()>=first)+unsigned(seconds()>=second)};
}
Counts IsotopeLab::counts() const{
    Counts out;
    for(unsigned i=0;i<size;++i){
        auto phase=sample(i).phase;
        if(!phase) ++out.parent;
        else if(phase==1) ++out.daughter;
        else ++out.stable;
    }
    return out;
}
double IsotopeLab::field(double x,double z) const{
    // Map coordinates relative to the emitter. Outside the calibrated annulus,
    // the display uses an empty cell. Panel centred at (1,0), width 1.6.
    auto settings=s_.settings;
    settings.distance=std::hypot(x,z);
    if(!distance_ok(settings.distance)) return 0;
    settings.shield=settings.shield && x>=1. && std::abs(z)<=.8*x;
    return nuc::measure(s_.material,s_.energy,settings,s_.mode).signal;
}
std::string IsotopeLab::save() const{
    auto s=s_;
    if(!s.policy.persistent){
        s.epoch_tick=s.tick=0;s.epoch_energy={};s.events=0;
    }
    auto& e=s.epoch_energy;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<"MAJOTO_ISO1 "<<s.clock<<' '<<s.tick<<' '<<s.epoch_tick<<' '<<s.seed<<' '<<unsigned(s.mode)<<' '
       <<s.policy.remote<<' '<<s.policy.offline<<' '<<s.policy.persistent<<' '<<s.policy.require_player<<' '
       <<s.settings.shield<<' '<<s.settings.online<<' '<<s.settings.cooling<<' '
       <<std::setprecision(std::numeric_limits<double>::max_digits10)<<s.settings.distance<<' '
       <<e.delayed<<' '<<e.heat<<' '<<e.generated<<' '<<e.rejected<<' '<<e.supplied<<' '<<s.events;
    auto line=out.str();
    return line+"#"+std::to_string(checksum(line));
}
void IsotopeLab::restore(std::string_view bytes){
    check(bytes.size()<=1024);
    const auto p=bytes.find('#');check(p!=bytes.npos);
    auto body=bytes.substr(0,p);check(bytes.substr(p+1)==std::to_string(checksum(body)));
    IsotopeState s;
    auto& e=s.epoch_energy;
    std::istringstream in{std::string(body)};
    in.imbue(std::locale::classic());
    std::string token;
    unsigned mode{};
    in>>token>>s.clock>>s.tick>>s.epoch_tick>>s.seed>>mode
       >>s.policy.remote>>s.policy.offline>>s.policy.persistent>>s.policy.require_player
       >>s.settings.shield>>s.settings.online>>s.settings.cooling>>s.settings.distance
       >>e.delayed>>e.heat>>e.generated>>e.rejected>>e.supplied>>s.events;
    check(in && in.eof() && token=="MAJOTO_ISO1" && mode<2 && distance_ok(s.settings.distance));
    check(s.epoch_tick<=s.tick && s.tick<=s.clock && s.clock<=limit && s.events==unsigned(s.tick>=half_tick));
    check(s.policy.persistent || !s.tick);
    validate_energy(e,s.epoch_tick);
    s.mode=Mode(mode);
    s.material=nuc::evolve({},seconds_of(s.tick));
    s.energy=at(s);validate_energy(s.energy,s.tick);
    IsotopeLab tmp;tmp.s_=s;check(tmp.save()==bytes);
    *this=tmp;
}
void IsotopeLab::save_file(const std::filesystem::path& path) const{
    auto bytes=save();IsotopeLab probe;probe.restore(bytes);
    platform::replace_file(path,std::as_bytes(std::span{bytes.data(),bytes.size()}));
}
void IsotopeLab::load_file(const std::filesystem::path& path){
    auto bytes=platform::read_file(path,1024);
    check(!bytes.empty());restore({reinterpret_cast<const char*>(bytes.data()),bytes.size()});
}
}
