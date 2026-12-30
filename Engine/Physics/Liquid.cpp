#include "Liquid.hpp"
#include "Thermal.hpp"
#include "Electric.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace ge::physics::service {
namespace {
void require(bool ok){if(!ok)throw std::invalid_argument("invalid station state");}
constexpr double step=1./Station::hz;
constexpr int delay=48;
constexpr std::uint64_t phases=3000000000ULL;
constexpr double startHeat=18.*(334000.+22.*4186.)+4.*(334000.+8.*4186.)-.25*5.*2090.;
const electric::Supply& circuit(bool heat){
    static const auto pump=electric::solve(std::array{electric::Generator{24.,.08,12.}},.25);
    static const auto element=electric::solve(std::array{electric::Generator{48.,.03,75.}},1.);
    return heat?element:pump;
}
}
Station Station::cabin(){
    Station s;
    s.cabin_=true;
    s.supply=Water::at(cabinMg+lineMg,295.15);
    s.receiving={};s.sealed={};
    return s;
}
void Station::disconnect(){
    // Disengaging the hose stops both the pump and any pending restart,
    // including when paused or during a fault. Contents stay in the line.
    if(!cabin_)throw std::logic_error("no aircraft connection");
    m.requested=false;m.valve=0.;m.lastEdge=m.ticks;
    halt();
}
std::int64_t Station::retained()const{
    std::int64_t mg=0;for(auto c:line)mg+=c.mg;return mg;
}
double Station::heatError()const{
    double total=supply.enthalpyJ+receiving.enthalpyJ+sealed.enthalpyJ;
    for(auto c:line)total+=c.enthalpyJ;
    const double initial=cabin_?Water::at(cabinMg+lineMg,295.15).enthalpyJ:startHeat;
    return total-initial-m.pumpJ-m.heaterJ+m.bathJ;
}
double Station::electricalError()const{return m.inputJ-m.cableJ-m.pumpJ-m.heaterJ;}
State Station::status()const{
    if(complete())return State::finished;
    if(!m.energized)return State::noPower;
    if(!m.probe)return State::missing;
    if(!m.admit)return State::shut;
    if(!m.requested)return State::idle;
    if(m.settle)return State::settling;
    return retained()<lineMg?State::priming:State::filling;
}
void Station::halt(){
    m.volts=m.amps=m.litresSec=0.;m.settle=0;
}
void Station::command(Command cmd){
    if(cmd==Command::pause){m.paused=!m.paused;return;}
    if(cmd==Command::precision){if(m.paused)m.fine=!m.fine;return;}
    if(m.paused)return;
    switch(cmd){
        case Command::run:
            if(complete())return;
            m.requested=!m.requested;if(m.requested)++m.starts;break;
        case Command::power:
            m.energized=!m.energized;
            if(!m.energized){++m.outages;m.lastFault=m.ticks;}else m.lastRecovery=m.ticks;
            break;
        case Command::valve:m.admit=!m.admit;break;
        case Command::sensor:
            m.probe=!m.probe;
            if(!m.probe){++m.faults;m.lastFault=m.ticks;}else m.lastRecovery=m.ticks;
            break;
        case Command::heater:if(cabin_)return;m.heating=!m.heating;return;
        default:throw std::invalid_argument("unknown station command");
    }
    m.lastEdge=m.ticks;halt();
    if(m.requested&&m.probe&&m.energized&&m.admit)m.settle=delay;
}
void Station::transfer(std::int64_t amount,double work){
    // Old fluid exits each full section first. Partial fills belong to the
    // segment even when stopped. No second owner maintains a delivery count.
    Water packet=supply.withdraw(amount);
    packet.heat(work);
    for(auto& c:line){
        auto next=c.withdraw(std::max<std::int64_t>(0,packet.mg+c.mg-cellMg));
        c.admit(packet);packet=next;
        if(!packet.mg)break;
    }
    receiving.admit(packet);
}
void Station::integrate(double dt,double airK,double receiverK){
    const auto& material=matter::lookup("water",1);
    auto exchange=[&](Water& w,double conductance,double environment){
        if(!w.mg)return;
        thermal::Body node{w.state().kelvin,w.kg()*material.cpLiquid};
        auto t=thermal::advance(node,{0.,environment,conductance},dt);
        w.heat(t.storedJ);m.bathJ+=t.rejectedJ;
    };
    auto account=[&](const electric::Supply& bus,double interval){
        m.inputJ+=(bus.loadW+bus.lineLossW)*interval;
        m.cableJ+=bus.lineLossW*interval;
        return bus.loadW*interval;
    };
    const auto action=status();
    const bool run=(action==State::priming||action==State::filling);
    const double goal=m.energized&&m.admit&&m.probe&&m.requested?1.:0.;
    m.valve=std::clamp(m.valve+std::clamp(goal-m.valve,-2.*dt,2.*dt),0.,1.);
    if(run){
        const auto& pump=circuit(false);
        // Controller metering uses the actual mass limits and retained line
        // contents. Synthetic pressure drop, pump efficiency and servo ramp.
        const auto room=goalMg()-delivered()-retained();
        const double volumetric=pump.loadW*.53*m.valve/150000.;
        const double raw=volumetric*material.density*1.e6*dt+m.fraction;
        const auto mg=std::min<std::int64_t>(static_cast<std::int64_t>(raw),room);
        m.fraction=raw-std::floor(raw);
        require(mg>0&&mg<=supply.mg&&room==goalMg()-withdrawn());
        const auto work=account(pump,dt);
        transfer(mg,work);m.pumpJ+=work;
        m.litresSec=volumetric*1000.;m.volts=pump.voltage;m.amps=pump.current;
        if(complete()){
            ++m.completions;m.requested=false;halt();m.fraction=0.;
        }
    }
    // A separate insulated, sealed ice sample. The thermostat clips the
    // electrical duty cycle at +5 C including the latent heat plateau.
    if(m.heating&&m.energized){
        const auto& h=circuit(true);
        const auto cap=sealed.kg()*(material.latent+5.*material.cpLiquid);
        const auto t=std::clamp((cap-sealed.enthalpyJ)/h.loadW,0.,dt);
        const auto energy=account(h,t);sealed.heat(energy);m.heaterJ+=energy;
        if(cap-sealed.enthalpyJ<1.e-7)m.heating=false;
    }
    exchange(supply,4.,airK);exchange(receiving,3.,receiverK);
    for(auto& c:line)exchange(c,.55,airK);
}
void Station::tick(double airK,double receiverK){
    if(m.fine){integrate(step*.5,airK,receiverK);integrate(step*.5,airK,receiverK);}
    else integrate(step,airK,receiverK);
    if(m.settle)--m.settle;
    ++m.ticks;
}
void Station::advance(double dt,double k,double receiverK){
    if(receiverK==0.)receiverK=k;
    require(receiverK>=274.15&&receiverK<=333.15);
    require(dt>=0.&&dt<=3600.&&k>=274.15&&k<=333.15);
    if(m.paused||dt==0.)return;
    auto next=*this;
    const auto t=m.carry+std::uint64_t(std::llround(dt*double(hz)*double(phases)));
    const int n=int(t/phases);
    next.m.carry=t%phases;
    for(int i=0;i<n;++i)next.tick(k,receiverK);
    next.validate();
    *this=next;
}
void Station::validate()const{
    const auto& r=m;
    if(cabin_){
        require(supply.mg>=0&&supply.mg<=cabinMg+lineMg&&receiving.mg>=0&&receiving.mg<=cabinMg);
        require(sealed.mg==0&&sealed.enthalpyJ==0.&&!r.heating&&r.heaterJ==0.);
    }else require(supply.mg>=8000000&&supply.mg<=18000000&&receiving.mg>=4000000&&receiving.mg<=12000000);
    auto bounded=[](double v,double upper){require(v>=0.&&v<=upper);};
    require(r.ticks<=1000000000000ULL&&r.lastFault<=r.ticks&&r.lastRecovery<=r.ticks&&r.lastEdge<=r.ticks);
    require(r.settle>=0&&r.settle<=delay&&r.completions==unsigned(complete())&&(!complete()||!r.requested));
    require(r.settle==0||(r.requested&&r.energized&&r.probe&&r.admit&&r.ticks-r.lastEdge==unsigned(delay-r.settle)));
    require((!r.requested||r.starts>0)&&(!complete()||r.starts>0));
    bounded(r.valve,1.);bounded(r.litresSec,1.);bounded(r.volts,24.);bounded(r.amps,12.);
    if(!r.requested||!r.energized||!r.probe||!r.admit||r.settle)
        require(r.litresSec==0.&&r.amps==0.&&r.volts==0.);
    require(r.fraction>=0.&&r.fraction<1.&&r.carry<phases);
    require(supply.state().iceKg==0.&&receiving.state().iceKg==0.);
    auto remaining=withdrawn();
    for(auto& c:line){
        require(c.mg==std::min<std::int64_t>(cellMg,remaining)&&c.state().iceKg==0.);
        remaining-=c.mg;
    }
    require(delivered()==remaining);
    if(!cabin_)require(sealed.mg==250000&&sealed.state().kelvin<=278.1500001);
    bounded(r.inputJ,200000.);bounded(r.pumpJ,cabin_?65000.:10000.);bounded(r.heaterJ,100000.);bounded(r.cableJ,10000.);
    if(!cabin_)require(std::abs(sealed.enthalpyJ+2612.5-r.heaterJ)<1.e-6);
    require(std::abs(heatError())<.001&&std::abs(electricalError())<1.e-5);
}
namespace {
template<class Visit,class S>void fields(Visit visit,S& s){
    visit(s.ticks,s.lastEdge,s.lastFault,s.lastRecovery,s.outages,s.faults,s.starts,s.completions,
          s.valve,s.litresSec,s.volts,s.amps,s.inputJ,s.cableJ,s.pumpJ,s.heaterJ,s.bathJ,s.carry,s.fraction,
          s.requested,s.energized,s.admit,s.probe,s.heating,s.paused,s.fine,s.settle);
}
}
std::string Station::save()const{
    validate();
    std::ostringstream o;
    o<<std::setprecision(17)<<(cabin_?"PW1 water ":"LQ1 water ")<<matter::lookup("water",1).revision;
    auto append=[&](const auto&... v){((o<<' '<<v),...);};
    for(auto& c:line)append(c.mg,c.enthalpyJ);
    append(supply.mg,supply.enthalpyJ,receiving.mg,receiving.enthalpyJ,sealed.mg,sealed.enthalpyJ);
    fields(append,m);
    return o.str();
}
Station Station::load(const std::string& text){
    require(text.size()<2048);
    std::istringstream in(text);
    std::string tag,id;unsigned rev{};
    require(bool(in>>tag>>id>>rev)&&(tag=="LQ1"||tag=="PW1"));matter::lookup(id,rev);
    Station s=tag=="PW1"?cabin():Station{};
    auto read=[&](auto&... v){require(bool((in>>...>>v)));};
    for(auto& c:s.line)read(c.mg,c.enthalpyJ);
    read(s.supply.mg,s.supply.enthalpyJ,s.receiving.mg,s.receiving.enthalpyJ,s.sealed.mg,s.sealed.enthalpyJ);
    fields(read,s.m);s.validate();require(text==s.save());return s;
}
}
