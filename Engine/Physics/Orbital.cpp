#include "Orbital.hpp"
#include "Electric.hpp"
#include "Thermal.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <sstream>
#include <source_location>
#include <iomanip>
#include <stdexcept>

namespace ge::physics::orbital {
namespace {
constexpr double pi=std::numbers::pi,inc=51.6*pi/180.,wallC=1650.,linkW=26.;
constexpr double sigma=5.670374419e-8,area=.56,emiss=.75,sunW=1361.;
constexpr double pvW=sunW*.42*.245;
const double rate=std::sqrt(Rack::mu/Rack::radius)/Rack::radius;
const double edge=pi-std::asin(world::space::earth_semimajor_m/Rack::radius);
void require(bool ok,std::source_location line=std::source_location::current()){
    if(!ok)throw std::invalid_argument("invalid orbital experiment, check "+std::to_string(line.line()));
}
double phase(double t){return std::fmod(t,2.*pi/rate)*rate;}
bool dark(double p){return p>=edge&&p<2.*pi-edge;}
struct Circuit{double voltage{},heat{},motor{},wire{};};
// Resistive device equivalents on a regulated bus. Cache the six states.
const auto circuits=[]{
    std::array<Circuit,6> table{};
    for(int n=1;n<6;++n){
        const std::array sources{electric::Generator{28.,.08,8.}};
        double motor=n%2?18.:0.,heat=49.*(n/2);
        auto p=electric::solve(sources,(motor+heat)/(28.*28.));
        const auto k=p.loadW/(motor+heat);
        table[n]={p.voltage,k*heat,k*motor,p.lineLossW};
    }
    table[0].voltage=28.;
    return table;
}();
}
Passage Rack::orbit(double t){
    require(std::isfinite(t)&&t>=0.&&t<=1.e12);
    const double p=phase(t),c=std::cos(p),s=std::sin(p);
    math::Vec3 up{c,s*std::cos(inc),s*std::sin(inc)};
    math::Vec3 pro{-s,c*std::cos(inc),c*std::sin(inc)};
    const auto position=up*radius;
    const auto sub=world::space::from_ecef(world::space::inertial_to_fixed(position,t));
    const double next=p<edge?edge:p<2.*pi-edge?2.*pi-edge:2.*pi+edge;
    return {position,pro*(radius*rate),{-s,c,0.},p,2.*pi/rate,sub.latitude_deg,sub.longitude_deg,
            (next-p)/rate,dark(p)};
}
void Rack::command(Key key){
    switch(key){
    case Key::Pump:run=!run;break;
    case Key::Reverse:reverse=!reverse;break;
    case Key::Heat:regulate=!regulate;break;
    case Key::Array:panel=!panel;break;
    case Key::Battery:battery=!battery;break;
    case Key::Pause:held=!held;break;
    case Key::Precision:require(held);fine=!fine;break;
    default:require(false);
    }
}
Power Rack::draw(bool shadow)const{
    const bool locked=pair[0].water.state().iceKg>1.e-9||pair[1].water.state().iceKg>1.e-9;
    const int motor=run&&!locked&&pair[reverse].water.mg>heel;
    const int heat=regulate?(int(pair[0].demand)+int(pair[1].demand)):0;
    const auto& bus=circuits[2*heat+motor];
    const double demand=bus.wire+bus.heat+bus.motor;
    const double solar=panel&&!shadow?pvW:0.;
    const bool shorted=demand>solar&&(!battery||batteryJ<=0.);
    const double k=shorted?solar/demand:1.;
    return {solar,demand,bus.motor*k,bus.heat*k,bus.wire*k,
        !solar&&(!battery||!batteryJ)?0.:bus.voltage,locked,shorted};
}
void Rack::integrate(double dt,bool shadow){
    const auto b=draw(shadow);
    const double solar=b.arrayW*dt,demand=b.demandW*dt;
    const double use=std::min(demand,solar+(battery?batteryJ:0.));
    const double store=battery?std::min(capacity-batteryJ,solar-use):0.;
    batteryJ=std::clamp(batteryJ+store,0.,capacity);
    const double duty=demand?use/demand:0.;
    const auto& circuit=circuits[2*(regulate?(int(pair[0].demand)+int(pair[1].demand)):0)
        +int(run&&!b.locked&&pair[reverse].water.mg>heel)];
    const double powered=dt*duty;
    const double heat=circuit.heat*powered,motor=circuit.motor*powered;
    sum.generatedJ+=solar;sum.shuntedJ+=std::max(0.,solar-use-store);
    sum.busJ+=use;sum.wireJ+=circuit.wire*powered;sum.unservedJ+=demand-use;
    sum.heaterJ+=heat;sum.pumpJ+=motor;
    if(motor>0.){
        auto& source=pair[reverse].water;
        auto& target=pair[!reverse].water;
        const auto moved=std::min(source.mg-heel,std::int64_t(std::llround(powered*4800.)));
        if(moved)target.admit(source.withdraw(moved));
        target.heat(motor);
        sum.movedMg+=moved;
        if(source.mg==heel)run=false;
    }
    const int count=int(pair[0].demand)+int(pair[1].demand);
    for(auto& vessel:pair){
        // Linearize T^4 by freezing one-step emissive conductance. An exact
        // wall ODE gives a time-integrated conduction term into the water.
        const double k=vessel.wallK,fluid=vessel.water.state().kelvin;
        const double g=area*emiss*sigma*k*k*k;
        const double incident=area*emiss*(209.+(shadow?0.:sunW*.142));
        const double local=vessel.demand&&count?heat/(dt*count):0.;
        thermal::Body shell{k,wallC};
        const auto energy=thermal::advance(shell,{incident+local,linkW*fluid/(linkW+g),linkW+g},dt);
        const double conduction=linkW/(linkW+g)*(energy.rejectedJ-fluid*g*dt);
        vessel.wallK=shell.kelvin;vessel.water.heat(conduction);
        const double emitted=g*(energy.rejectedJ+linkW*fluid*dt)/(linkW+g);
        sum.radiantJ+=incident*dt-emitted;
        const double updated=vessel.water.state().kelvin;
        if(updated<277.)vessel.demand=true;
        if(updated>279.)vessel.demand=false;
    }
}
void Rack::advance(double seconds){
    require(std::isfinite(seconds)&&seconds>=0.&&seconds<=86400.);
    if(held||!seconds)return;
    // Fixed 1/4 second controller, integer sub-tick accounting. Precision
    // mode quarters the wall/power step without losing the residual time.
    constexpr std::uint64_t scale=3600000000ULL;
    const auto units=carry+std::uint64_t(std::llround(seconds*4.*scale));
    carry=units%scale;
    const int n=fine?4:1;
    for(std::uint64_t j=0;j<units/scale;++j){
        const double dt=.25/n;
        for(int i=0;i<n;++i)integrate(dt,dark(phase(time()+(i+.5)*dt)));
        ++ticks;
    }
}
double Rack::heatError()const{
    double residual=-(sum.heaterJ+sum.pumpJ+sum.radiantJ);
    for(const auto& a:pair)residual+=a.water.enthalpyJ+wallC*a.wallK;
    for(const auto& a:Rack{}.pair)residual-=a.water.enthalpyJ+wallC*a.wallK;
    return residual;
}
double Rack::powerError()const{
    return capacity+sum.generatedJ-batteryJ-sum.shuntedJ-sum.busJ;
}
void Rack::check()const{
    require(ticks<4000000000000ULL&&carry<3600000000ULL&&batteryJ>=0.&&batteryJ<=capacity);
    require(pair[0].water.mg>=heel&&pair[0].water.mg<=inventory-heel&&
            pair[1].water.mg==inventory-pair[0].water.mg);
    for(auto& a:pair){
        const double k=a.water.state().kelvin;
        require(a.wallK>=230.&&a.wallK<=363.&&(a.demand?k<=279.:k>=277.));
    }
    require(sum.generatedJ>=0.&&sum.generatedJ<=time()*(pvW+.0001)+.001);
    require(sum.shuntedJ>=0.&&sum.shuntedJ<=sum.generatedJ+.001);
    for(double x:{sum.busJ,sum.wireJ,sum.heaterJ,sum.pumpJ,sum.unservedJ})
        require(x>=0.&&x<=time()*125.+.01);
    const double eps=.0001+time()*1.e-8;
    if(!(std::abs(heatError())<eps&&std::abs(powerError())<eps&&
            std::abs(sum.busJ-sum.heaterJ-sum.pumpJ-sum.wireJ)<eps))
        throw std::invalid_argument("orbital ledger t="+std::to_string(time())+" heat="+std::to_string(heatError())+
             " power="+std::to_string(powerError())+" bus="+std::to_string(sum.busJ-sum.heaterJ-sum.pumpJ-sum.wireJ));
    require(sum.movedMg>=std::abs(pair[0].water.mg-6000000LL)&&sum.movedMg<=time()*4810.);
}
std::string Rack::save()const{
    check();std::ostringstream s;
    s<<std::setprecision(17)<<"OR1 "<<ticks<<' '<<carry<<' '<<batteryJ<<' '
     <<run<<' '<<reverse<<' '<<regulate<<' '<<panel<<' '<<battery<<' '<<held<<' '<<fine;
    for(auto& a:pair)s<<' '<<a.water.mg<<' '<<a.water.enthalpyJ<<' '<<a.wallK<<' '<<a.demand;
    s<<' '<<sum.generatedJ<<' '<<sum.shuntedJ<<' '<<sum.busJ<<' '<<sum.wireJ<<' '
     <<sum.pumpJ<<' '<<sum.heaterJ<<' '<<sum.radiantJ<<' '<<sum.unservedJ<<' '<<sum.movedMg;
    return s.str();
}
Rack Rack::load(const std::string& data){
    std::istringstream in(data);Rack z;std::string tag;
    in>>tag>>z.ticks>>z.carry>>z.batteryJ>>z.run>>z.reverse>>z.regulate>>z.panel>>z.battery>>z.held>>z.fine;
    for(auto& a:z.pair)in>>a.water.mg>>a.water.enthalpyJ>>a.wallK>>a.demand;
    auto& s=z.sum;
    in>>s.generatedJ>>s.shuntedJ>>s.busJ>>s.wireJ>>s.pumpJ>>s.heaterJ>>s.radiantJ>>s.unservedJ>>s.movedMg;
    require(in&&tag=="OR1"&&in.peek()==EOF);
    require(z.save()==data);return z;
}
}
