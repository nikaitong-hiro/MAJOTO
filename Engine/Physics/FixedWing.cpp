#include "Physics/FixedWing.hpp"
#include "Physics/AirMotion.hpp"
#include "Physics/ActuatorTravel.hpp"
#include "Physics/AircraftMotion.hpp"
#include "Physics/MeasuredWings.hpp"
#ifdef MAJOTO_ACTUATOR_TIMES
#include "Physics/ActuatorTimes.hpp"
#else
namespace ge::physics::travel {
constexpr double gearRate(int,double fallback){return fallback;}
constexpr double flapRate(int,double fallback){return fallback;}
}
#endif
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string_view>

namespace ge::physics {
namespace {
constexpr double g=9.81, seaDensity=1.225, rad=std::numbers::pi_v<double>/180.;
constexpr double maxStep=1./120.,maxWind=30.,maxWheelSide=9.;

math::Vec3 forward(double heading){
    return {std::sin(heading*rad),0.,-std::cos(heading*rad)};
}
math::Vec3 right(double heading){
    return {std::cos(heading*rad),0.,std::sin(heading*rad)};
}

struct Profile {
    const shape::Mesh* mesh;
    double mass,bias,efficiency,stallAngle,clMax,drag,rotate,roll,bankLimit;
    bool fighter=false,prop=false;
    const shape::Motor& motor() const{return shape::powerplants[mesh-shape::aircraft];}
    double area=mesh->area,span=mesh->span;
};
static_assert(std::size(shape::aircraft)==aircraftCount && WingLoads::count==8);
constexpr Profile fleet[]{
    {shape::aircraft+0,66000.,.265,1.00,15.,1.56,.0185,70.,32.,42.},
    {shape::aircraft+1,54200.,.29,1.18,14.,1.68,.024,77.,27.,42.},
    {shape::aircraft+2,20100.,.18,1.34,23.,1.62,.023,72.,110.,68.,true},
    {shape::aircraft+3,29900.,.13,1.19,15.,1.23,.032,91.,72.,59.,true},
    {shape::aircraft+4,135600.,.31,1.12,15.,1.72,.026,72.,21.,36.,false,true}
};

// Cache the fixed planform terms. Force and velocity are still evaluated per step.
struct WingFit {
    double slope{},twistOffset{},tailPitch{},tailYaw{};
    std::array<double,WingLoads::count> gradient{},highLift{},leading{},lateral{};
    explicit WingFit(const shape::Mesh& mesh){
        double liftSum=0.,armSum=0.;
        const double ar=mesh.span*mesh.span/mesh.area;
        for(int i=0;i<WingLoads::count;++i){
            const auto& s=mesh.stations[i];
            const double liftGradient=2.*std::numbers::pi_v<double>*ar*rad/
                (2.+std::sqrt(4.+ar*ar*(1.+s.sweepTan*s.sweepTan)));
            gradient[i]=liftGradient;
            highLift[i]=(s.flapArea*std::sin(rad*s.flapDeg)+.25*s.slatArea*std::sin(rad*s.slatDeg))/s.area;
            leading[i]=.25*s.slatArea*std::sin(rad*s.slatDeg)/s.area;
            lateral[i]=s.rollArea*std::sin(rad*s.rollDeg)/s.area;
            liftSum+=2.*s.area*highLift[i];
            armSum+=2.*s.y*s.area*lateral[i];
            slope+=2.*s.area*liftGradient/mesh.area;
            twistOffset+=2.*s.area*liftGradient*(s.incidence-mesh.incidence)/mesh.area;
        }
        // Preserve calibrated total authority in attached, uniform flow only.
        if(!(liftSum>0. && armSum>0.))throw std::logic_error("Incomplete control surface geometry");
        for(int i=0;i<WingLoads::count;++i){
            highLift[i]*=mesh.area/liftSum;
            leading[i]*=mesh.area/liftSum;
            lateral[i]*=mesh.area*mesh.span/armSum;
        }
        // Non-dimensional empennage volumes modulate damping and fin response.
        tailPitch=std::clamp(mesh.hArea*mesh.hArm*mesh.span/(mesh.area*mesh.area),.30,1.55);
        tailYaw=std::clamp(mesh.vArea*mesh.vArm/(mesh.area*mesh.span),.018,.12);
    }
};
const std::array<WingFit,aircraftCount> fits{
    WingFit(shape::aircraft[0]),WingFit(shape::aircraft[1]),WingFit(shape::aircraft[2]),
    WingFit(shape::aircraft[3]),WingFit(shape::aircraft[4])};
const WingFit& fit(const Profile& p){return fits[p.mesh-shape::aircraft];}

// Wheel datum to wing centre, pitch/roll inertia and engine time constants are
// game tuning parameters. Inertia units kg m^2, geometry in m, time in s.
struct Dynamics {
    double wingHeight,spoolUp,spoolDown,cmFlap,clRoll;
};
constexpr Dynamics jets[]{
    {3.65,1.30,.83,.102,.086},
    {3.05,1.68,.98,.126,.081},
    {1.96,.87,.58,.039,.121},
    {2.23,1.19,.73,.05,.104},
    {4.4,2.35,1.52,.107,.067}
};

// An aircraft can enter the solver only under its own generated mesh ID.
static_assert(std::size(shape::powerplants)==aircraftCount);
static_assert(std::size(fleet)==aircraftCount && std::size(jets)==aircraftCount);
static_assert([]{
    for(int i=0;i<aircraftCount;++i){
        const auto& plant=shape::powerplants[i];
        if(plant.id!=aircraftNames[i] || plant.count!=station_count(i) || plant.model.empty() ||
           (plant.wet>0.)!=fleet[i].fighter || (plant.equivalent>0.)!=fleet[i].prop ||
           (plant.rated>0.)==fleet[i].prop)return false;
        if(aircraftNames[i].empty() || fleet[i].mesh!=&shape::aircraft[i] ||
           shape::aircraft[i].id!=aircraftNames[i] || shape::aircraft[i].file.empty())return false;
        for(int j=0;j<i;++j)
            if(aircraftNames[i]==aircraftNames[j] || shape::aircraft[i].file==shape::aircraft[j].file)return false;
    }
    return true;
}(),"Missing, duplicated or mismatched aircraft geometry");

double ground_factor(const Profile& p,const Dynamics& d,double height){
    const double relative=(std::max(0.,height)+d.wingHeight)/p.span;
    const double x=std::clamp(1.-relative/.65,0.,1.);
    return x*x*(3.-2.*x);
}

// Flight director asks for a bank or pitch, never sets a rotation directly.
// Convert rate error to a limited control moment coefficient. Dynamic pressure,
// available surface travel and angular damping limit the actual acceleration.
void rotate_axis(double& angle,double& rate,double target,double maxRate,double momentScale,
                 double limit,double damping,double bias,double low,double high,double dt){
    const double command=std::clamp((target-angle)*2.55,-maxRate,maxRate);
    const double actuator=std::clamp((command-rate)*6.4*rad/std::max(momentScale,.001),-limit,limit);
    const double acceleration=momentScale*(actuator+bias-damping*rate*rad)/rad;
    rate=std::clamp(rate+dt*acceleration,-2.*maxRate,2.*maxRate);
    angle=std::clamp(angle+dt*rate,low,high);
    if((angle==low && rate<0.) || (angle==high && rate>0.))rate=0.;
}

// Piecewise standard atmosphere. Height is treated as geopotential metres.
// The flight solver needs only static values, not the instrument inversion.
constexpr double gas=287.05287,T0=288.15,p0=101325.,standardG=9.80665;
struct Air {
    double density,mach,temperature,pressure,sound;
    [[nodiscard]] double equivalent_speed(double speed) const{
        return speed*std::sqrt(density/seaDensity);
    }
};
Air air_at(double height,double speed){
    const double h=std::clamp(height,-500.,32000.);
    const double t=T0-.0065*std::min(h,11000.);
    double pressure=p0*std::pow(t/T0,standardG/(gas*.0065));
    if(h>11000.)pressure*=std::exp(-(std::min(h,20000.)-11000.)*standardG/(gas*t));
    const double temperature=t+.001*std::max(0.,h-20000.);
    if(h>20000.)pressure*=std::pow(t/temperature,standardG/(gas*.001));
    const double sound=std::sqrt(1.4*gas*temperature);
    return {pressure/(gas*temperature),speed/sound,temperature,pressure,sound};
}

// Impact pressure / static pressure. Above Mach 1 use stagnation pressure
// behind the normal shock. The shock-free expression is inaccurate there.
double pitot(double mach){
    const double m2=mach*mach;
    if(mach<=1.)return std::expm1(3.5*std::log1p(.2*m2));
    return std::pow(1.2*m2,3.5)*std::pow(2.4/(2.8*m2-.4),2.5)-1.;
}
double calibrated(double impact){
    const double q=impact/p0,a0=std::sqrt(1.4*gas*T0);
    if(q<=pitot(1.))return a0*std::sqrt(5.*std::expm1((2./7.)*std::log1p(q)));
    double lo=1.,hi=2.;
    while(pitot(hi)<q)hi*=2.;
    for(int i=0;i<48;++i){
        const double mid=.5*(lo+hi);
        if(pitot(mid)<q)lo=mid;else hi=mid;
    }
    return a0*.5*(lo+hi);
}

struct Envelope {
    double onset,peak,wave,relief,limitMach,limitEas;
    double ramGain{},heatStart{},heatSeconds{},coolSeconds{};
};
// These are individual game fits, not certified limits or engine decks.
// LimitEas is a dynamic-pressure reference.
constexpr Envelope limits[]{
    {.76,1.02,.023,.05,.82,180.06},
    {.79,1.04,.027,.07,.88,185.},
    {.825,1.12,.017,.53,2.35,383.,1.06,2.19,32.,39.},
    {.845,1.16,.020,.64,2.83,333.,2.80,2.67,25.,48.},
    {.68,.96,.029,.08,.77,184.}
};
static_assert(std::size(limits)==aircraftCount);
const Envelope& envelope(const Profile& p){return limits[p.mesh-shape::aircraft];}
double blend(double a,double b,double value){
    const double x=std::clamp((value-a)/(b-a),0.,1.);
    return x*x*(3.-2.*x);
}
double excess(const Envelope& e,const Air& air){
    return std::max(air.mach/e.limitMach,air.equivalent_speed(air.sound*air.mach)/e.limitEas);
}

double turn_heading(double deg){
    const auto value=std::fmod(deg,360.);
    const auto wrapped=value<0.?value+360.:value;
    return wrapped>=360.?0.:wrapped;
}

double move_toward(double a,double b,double limit){return a+std::clamp(b-a,-limit,limit);}
double axis(double value){return std::isfinite(value)?std::clamp(value,-1.,1.):0.;}

bool finite(math::Vec3 point){
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

double slope(const Profile& p,Air air){return p.efficiency*fit(p).slope/(p.fighter?1.+.20*air.mach*air.mach:1.);}
double flap_bias(const Profile& p){return p.fighter?.28:p.mesh==shape::aircraft?.62:.75;}
double ceiling(const Profile& p,double flaps){return p.clMax+(p.fighter?.26:.69)*flaps;}
double stall_angle(const Profile& p,Air air,double flaps,double alpha){
    const double transonic=std::clamp((air.mach-.65)*6.,0.,1.)*std::clamp((1.12-air.mach)*7.,0.,1.);
    const double limit=p.fighter?p.stallAngle-(p.stallAngle>20.?3.:4.)*transonic:p.stallAngle+2.*flaps;
    return limit*(alpha<0.?.8:1.);
}

struct Forces {
    WingLoads panels{};
    double lift{},drag{};
};

// The mesh's area-weighted quarter chord is the torque datum.
// Angular velocity crossed with the local section arm in body coordinates gives each strip its own velocity. Integrate
// opposing strips together to preserve exact symmetry in straight flight.
Forces aerodynamic(const Profile& p,Air air,math::Vec3 velocity,math::Vec3 omega,double cg,
                   double gear,double flaps,double spoiler,double nearGround,double roll=0.){
    Forces total;
    auto& loads=total.panels;
    loads.area=p.area;
    const double a=slope(p,air);
    const double factor=(1.-.16*spoiler)*(1.+.035*nearGround);
    const double induced=p.area*(1.-.29*nearGround)/(std::numbers::pi_v<double>*p.span*p.span*(p.fighter?.72:.81));
    const auto& envelopeData=envelope(p);
    const double waveDrop=1.-envelopeData.relief*blend(envelopeData.peak,2.25,air.mach);
    const double overload=blend(.94,1.17,excess(envelopeData,air));
    const double cd0=p.drag+.035*gear+.077*spoiler+.042*overload;
    const auto& mesh=*p.mesh;
    const double extra=p.mesh==shape::aircraft+2 && velocity.x>0.?
        su27Leading(flaps,std::atan2(velocity.z,velocity.x)/rad)-flaps:0.;
    for(int i=0;i<WingLoads::count;++i){
        const auto& wing=mesh.stations[i];
        const double area=wing.area,arm=wing.y;
        const double deployed=fit(p).highLift[i]*flaps+fit(p).leading[i]*extra;
        const double high=ceiling(p,deployed);
        const double delta=fit(p).lateral[i]*roll;
        const double twist=wing.incidence-mesh.incidence;
        const double dx=.75*wing.leading+.25*wing.trailing-mesh.quarter;
        const double dz=mesh.height-wing.height;
        const double gain=a*fit(p).gradient[i]/fit(p).slope;
        const double spanFlow=wing.sweepTan/(1.+wing.sweepTan*wing.sweepTan);
        // Use local quarter-chord sweep to delay the onset of the drag rise.
        const double delay=.12*(1.-1./std::hypot(1.,wing.sweepTan));
        const double wave=blend(envelopeData.onset+delay,envelopeData.peak+delay,air.mach)*waveDrop*envelopeData.wave;
        const auto sample=[&](double sign,WingStrip& strip){
            const double y=sign*arm;
            const math::Vec3 v=velocity+math::cross(omega,{dx-cg,y,dz});
            const double xz2=v.x*v.x+v.z*v.z,sq=xz2+v.y*v.y;
            strip.y=y;strip.area=area;
            if(sq<1.e-16){strip.edge=stall_angle(p,air,deployed,0.);return;}
            const double speed=std::sqrt(sq),xz=std::sqrt(xz2);
            // Sweep changes normal flow under sideslip. Include geometric dihedral
            // and a partial finite-span response to crossflow.
            const double alpha=std::atan2(v.z+sign*.45*wing.dihedralTan*v.y,v.x)/rad+twist;
            const double sweepFlow=std::clamp(1.+.70*sign*spanFlow*v.y/speed,.60,1.40);
            const double edge=stall_angle(p,air,deployed,alpha)-std::abs(spanFlow)*arm*2./mesh.span;
            const double separation=std::clamp((std::abs(alpha)-edge)/11.,0.,1.);
            const double available=(1.-.60*separation)*factor;
            const double clean=p.bias+gain*alpha;
            const double raised=clean+flap_bias(p)*deployed;
            const double base=std::clamp(raised,-.78*high,high)*available;
            const double cl=std::clamp(raised-sign*delta,-.78*high,high)*available;
            const double cd=cd0+wave+(p.fighter?.022:.044)*deployed+cl*cl*induced+.38*v.y*v.y/sq+.19*separation;
            const double qArea=.5*air.density*sq*area*sweepFlow;
            if(xz>1.e-8){
                strip.flapLift=qArea*(base-std::clamp(clean,-.78*p.clMax,p.clMax)*available);
                strip.rollLift=qArea*(cl-base);
            }
            strip.speed=speed;strip.alpha=alpha;strip.edge=edge;strip.separation=separation;
            strip.lift=xz>1.e-8?qArea*cl:0.;strip.drag=qArea*cd;
            // Lift is perpendicular to local motion. Drag opposes it.
            const double normal=strip.lift/std::max(xz,1.e-8);
            strip.force=math::Vec3{v.z*normal,0.,-v.x*normal}-v*(strip.drag/speed);
            if(separation>0.)loads.detachedArea+=area;
        };
        auto& l=loads.left[i];auto& r=loads.right[i];
        sample(-1.,l);
        if(delta==0. && omega.x==0. && omega.z==0. && velocity.y==0.) {
            r=l;r.y=arm;
            if(l.separation>0.)loads.detachedArea+=area;
        }else sample(1.,r);
        loads.flapLift+=l.flapLift+r.flapLift;
        loads.controlRoll+=arm*(l.rollLift-r.rollLift);
        loads.leftLift+=l.lift;loads.rightLift+=r.lift;
        loads.force=loads.force+(l.force+r.force);
        const auto pair=l.force+r.force;
        loads.roll+=arm*(r.force.z-l.force.z)-dz*pair.y;
        loads.pitch+=dz*pair.x-dx*pair.z;
        loads.yaw+=arm*(l.force.x-r.force.x)+dx*pair.y;
        total.drag+=l.drag+r.drag;
    }
    total.lift=loads.lift();
    return total;
}

double trim_alpha(const Profile& p,Air air,double speed,double bank,double flaps){
    const double scale=.5*air.density*speed*speed*p.area;
    const double lift=p.mass*g/std::max(p.fighter?.40:.62,std::cos(bank*rad));
    return std::clamp((lift/std::max(1500.,scale)-p.bias-flap_bias(p)*flaps)/slope(p,air)-fit(p).twistOffset/fit(p).slope,-5.,p.fighter?13.:9.);
}

double thrust_limit(const Profile& p,Air air){
    const auto& engine=p.motor();
    if(p.prop){
        // One actuator disk per coaxial pair. Calibrate an effective air
        // power from the equivalent rating. Never add residual jet thrust
        // to an equivalent power rating that already accounts for it.
        const double v=air.sound*air.mach;
        const double power=engine.equivalent*std::pow(air.density/seaDensity,.48)*
                           (.72+.12*blend(0.,125.,v)-.14*blend(.64,.90,air.mach));
        const double area=std::numbers::pi_v<double>*.25*engine.diameter[0]*engine.diameter[0];
        const double cube=power/(2.*air.density*area);
        // Positive root of vi (V + vi)^2 = P/(2 rho A). Monotone
        // and finite at rest. The static solution is an upper bound.
        double induced=std::cbrt(cube);
        for(int i=0;i<7;++i){
            const double inflow=v+induced;
            induced-=(induced*inflow*inflow-cube)/(inflow*(v+3.*induced));
        }
        return engine.count*power/(v+induced);
    }
    const double thrust=engine.count*engine.rated;
    if(p.fighter){
        const auto& e=envelope(p);
        const double recovery=blend(.68,e.limitMach,air.mach);
        const double lapse=std::pow(air.density/seaDensity,.68-.11*recovery);
        const double flow=1.-.20*blend(.66,1.05,air.mach)+.40*e.ramGain*recovery;
        return thrust*lapse*flow;
    }
    const double lapse=1.-.78*std::clamp((air.mach-.66)/.24,0.,1.);
    return thrust*std::pow(air.density/seaDensity,.68)*lapse;
}

double augmentation(const Profile& p,const Air& air,double dry){
    if(!p.fighter)return 0.;
    const auto& e=envelope(p);
    const double wet=p.motor().count*p.motor().wet*std::pow(air.density/seaDensity,.59)*
        (1.+e.ramGain*blend(.68,e.limitMach,air.mach));
    return std::max(0.,wet-dry);
}

void require(bool value){
    if(!value) throw std::invalid_argument("Invalid fixed-wing state or input");
}

struct Fields {
    std::string_view text;
    std::string_view next(){
        require(!text.empty() && text.front()!=' ');
        const auto end=text.find(' ');
        const auto value=text.substr(0,end);
        text.remove_prefix(end==text.npos?text.size():end+1);
        return value;
    }
    template<class T> T read(){
        const auto token=next();
        const auto end=token.data()+token.size();
        T val{};
        const auto result=std::from_chars(token.data(),end,val);
        require(result.ec==std::errc{} && result.ptr==end);
        return val;
    }
    bool flag(){
        const auto value=read<int>();
        require(value==0 || value==1);
        return value!=0;
    }
};

template<class T> void append(std::string& text,T value){
    char buffer[64];
    const auto result=std::to_chars(buffer,buffer+sizeof(buffer),value);
    if(result.ec!=std::errc{}) throw std::runtime_error("Fixed-wing state encoding failed");
    text.push_back(' ');
    text.append(buffer,result.ptr);
}
}

AmbientAir AmbientAir::at(double altitude){
    require(std::isfinite(altitude));
    const auto local=air_at(altitude,0.);
    return {local.density,local.sound,local.temperature,local.pressure};
}

AirData AirData::sample(double altitude,double speed){
    require(std::isfinite(altitude) && speed>=0. && speed<=2000.);
    const auto a=air_at(altitude,speed);
    const double qc=a.pressure*pitot(a.mach);
    return {a.temperature,a.pressure,a.density,a.sound,a.mach,.5*a.density*speed*speed,
            qc,a.equivalent_speed(speed),::ge::physics::calibrated(qc)};
}

double FixedWing::speed_warning() const{
    return excess(limits[type_],air_at(position.y,true_speed()));
}

void FixedWing::arm_reheat(bool enable){
    require(interceptor(type_) && !failed && (!enable || !starved()));
    armed_=enable;
}

void FixedWing::advance_reheat(double mach,double dt){
    if(!interceptor(type_))return;
    const auto& h=limits[type_];
    // Reversible heat protection. Estimates are for a game, not metal temperatures.
    double hottest=0.;
    for(int i=0;i<engine_count();++i){
        auto& e=engines_[i];
        if(e.offline || starved())e.reheat=0.;
        const double demand=armed_ && !protected_ && !e.offline && !starved()?
            blend(.82,1.,std::min(e.spool,e.lever)):0.;
        e.reheat=move_toward(e.reheat,demand,dt*(demand>e.reheat?1.65:3.25));
        hottest=std::max(hottest,e.reheat);
    }
    const double hot=blend(h.heatStart,h.limitMach,mach)*hottest;
    heat_=std::clamp(heat_+dt*(hot/h.heatSeconds-(1.-hot)/h.coolSeconds),0.,1.);
    if(heat_>=1.)protected_=true;
    if(heat_<=.45)protected_=false;
}

void FixedWing::reset(int type,math::Vec3 wheels,double headingDeg,double initialSpeed){
    reset(type,wheels,headingDeg,initialSpeed,airframe(type).standard);
}

void FixedWing::reset(int type,math::Vec3 wheels,double headingDeg,double initialSpeed,LoadSheet dispatch){
    require(valid_load(type,dispatch));
    require(type>=0 && type<aircraftCount && finite(wheels) && std::isfinite(headingDeg) &&
            std::abs(wheels.x)<=1.e9 && std::abs(wheels.y)<=1.e6 && std::abs(wheels.z)<=1.e9 &&
            initialSpeed>=0. && initialSpeed<=(interceptor(type)?1050.:360.));
    *this=FixedWing{};
    type_=type;
    dispatch_=dispatch;
    position=wheels;
    heading=turn_heading(headingDeg);
    speed=initialSpeed;
    launchHeight_=wheels.y;
    flapTrim_=initialSpeed==0.?1.:0.;
    grounded=initialSpeed==0.;
    if(!grounded){
        gear=flaps=0.;
        auto p=fleet[type_];
        p.mass=mass().kg;
        const auto air=air_at(wheels.y,speed);
        pitch=trim_alpha(p,air,speed,0.,0.);
        const auto init=aerodynamic(p,air,{speed*std::cos(pitch*rad),0.,speed*std::sin(pitch*rad)},{},0.,0.,0.,0.,0.);
        const auto drag=init.drag;
        if(!starved())throttle=thrust_=std::clamp(drag/thrust_limit(p,air),0.,1.);
        const double ref=.5*air.density*speed*speed*p.area*p.area/p.span;
        cgTrim_=std::clamp((-mass().cg*init.panels.force.z-init.panels.pitch)/std::max(1.,ref),-.40,.40);
    }
    initialize_engines();
}

void FixedWing::initialize_engines(){
    selected_=0;
    engines_.fill({throttle,thrust_,0.,false});
}

const JetEngine& FixedWing::engine(int station) const{
    require(station>=1 && station<=engine_count());
    return engines_[station-1];
}

double FixedWing::engine_arm(int station) const{
    require(station>=1 && station<=engine_count());
    return shape::powerplants[type_].arm[station-1];
}

std::string_view FixedWing::engine_model() const{return shape::powerplants[type_].model;}

double FixedWing::available_thrust() const{
    const auto& p=fleet[type_];
    const double v=grounded?std::max(0.,speed-math::dot(wind_,forward(heading))):true_speed();
    const auto air=air_at(position.y,v);
    return thrust_limit(p,air)/engine_count();
}

bool FixedWing::engine_out() const{
    for(int i=0;i<engine_count();++i)if(engines_[i].offline)return true;
    return false;
}

double FixedWing::mean(double JetEngine::*field) const{
    const double first=engines_[0].*field,second=engines_[1].*field;
    if(engine_count()==2)return (first+second)*.5;
    if(engine_count()==4)return ((first+engines_[3].*field)+(second+engines_[2].*field))*.25;
    const double third=engines_[2].*field;
    // Preserve the exact trim value and old replay when all stations agree.
    return first==second && second==third?first:(first+second+third)/3.;
}

void FixedWing::select_engine(int station){
    require(!failed && station>=0 && station<=engine_count());
    if(!station)for(auto& e:engines_)e.lever=throttle;
    selected_=station;
}

void FixedWing::set_engine_out(int station,bool offline){
    require(!failed && station>=1 && station<=engine_count());
    if(!offline && starved())return;
    engines_[station-1].offline=offline;
    if(offline)engines_[station-1].reheat=0.;
}

void FixedWing::set_lever(int station,double value){
    require(!failed && station>=1 && station<=engine_count() && value>=0. && value<=1.);
    selected_=station;
    engines_[station-1].lever=value;
    throttle=mean(&JetEngine::lever);
}

void FixedWing::advance_engines(double input,double dt){
    const auto& d=jets[type_];
    if(!selected_)throttle=std::clamp(throttle+.32*input*dt,0.,1.);
    for(int i=0;i<engine_count();++i){
        auto& e=engines_[i];
        if(!selected_)e.lever=throttle;
        else if(selected_==i+1)e.lever=std::clamp(e.lever+.32*input*dt,0.,1.);
        const bool cut=e.offline || starved();
        const double target=cut?0.:e.lever;
        const double tau=cut?.62:target>e.spool?d.spoolUp:d.spoolDown;
        e.spool+=(target-e.spool)*(-std::expm1(-dt/tau));
        const double drag=cut?1.:0.;
        if(e.windmill!=drag){
            e.windmill+=(drag-e.windmill)*(-std::expm1(-dt/(cut?.85:1.15)));
            if(std::abs(e.windmill-drag)<1.e-10)e.windmill=drag;
        }
        // Visual rate only. Windmilling depends on airflow, never on render time.
        const double flow=std::clamp(true_speed()/160.,0.,1.);
        const double rate=(type_==4?6.:9.)*e.spool+(cut?0.:.65)+1.4*flow*e.windmill;
        auto& phase=surfaces_.phase[i];
        phase+=dt*rate;phase-=std::floor(phase);
    }
    if(selected_)throttle=mean(&JetEngine::lever);
    thrust_=mean(&JetEngine::spool);
}

double FixedWing::rotation_speed() const{
    const auto& ref=fleet[type_];
    return ref.rotate*std::sqrt(mass().kg/ref.mass);
}

double FixedWing::fuel_flow(double limit,double extra) const{
    if(failed || starved())return 0.;
    double total=0.;
    for(int i=0;i<engine_count();++i){
        const auto& e=engines_[i];
        if(!e.offline && (e.lever>0. || e.spool>1.e-6 || e.reheat>0.))
            total+=(type_==0?.065:type_==1?.055:type_==4?.071:.087)+
                (type_==0?1.38e-5:type_==1?1.78e-5:type_==4?1.29e-5:2.05e-5)*e.spool*limit/engine_count()+
                e.reheat*(.000068*extra+.000011*limit)/engine_count();
    }
    return total;
}

double FixedWing::fuel_flow() const{
    const double v=grounded?std::max(0.,speed-math::dot(wind_,forward(heading))):true_speed();
    const auto air=air_at(position.y,v);
    const auto& p=fleet[type_];
    const double limit=thrust_limit(p,air);
    return fuel_flow(limit,augmentation(p,air,limit));
}

Propulsion FixedWing::propulsion(double totalLimit,double dynamicPressure,double extra) const{
    if(starved())totalLimit=0.;
    const double unit=totalLimit/engine_count();
    const double lost=dynamicPressure*(type_==0?.54:type_==1?.31:type_==4?1.17:.25); // equivalent extra drag area in m^2
    Propulsion forces{totalLimit*thrust_,0.,0.};
    for(int station=1;station<=engine_count();++station){
        const auto& e=engine(station);
        const double drag=lost*e.windmill;
        const double boost=starved()?0.:extra*e.reheat/engine_count();
        forces.gross+=boost;
        forces.drag+=drag;
        // In forward/right/down axes (r x F).z = -y Fx. Centre engine has zero arm.
        forces.yaw+=mechanics::Loads::moment({0.,engine_arm(station),0.},{unit*e.spool+boost-drag,0.,0.}).z;
    }
    return forces;
}

Propulsion FixedWing::propulsion() const{
    if(failed)return {};
    const auto speedAir=grounded?std::max(0.,speed-math::dot(wind_,forward(heading))):true_speed();
    const auto air=air_at(position.y,speedAir);
    const auto& p=fleet[type_];
    const double dry=thrust_limit(p,air);
    return propulsion(dry,.5*air.density*speedAir*speedAir,augmentation(p,air,dry));
}

FlightInput FixedWing::balance_thrust() const{
    if(failed || grounded || speed<25.)return {};
    auto p=fleet[type_];
    p.rotate=rotation_speed();p.mass=mass().kg;
    const double moment=propulsion().yaw;
    // Cancelling the torque with the fin creates side force 1.85 * M / span.
    // Tilt lift against that force, subtract the coordinator's expected turn rate.
    const double tilt=std::atan(-1.85*moment/(p.span*p.mass*g));
    const double authority=std::clamp(equivalent_speed()/(p.rotate*.83),.01,1.);
    // Compensate the time needed to roll into that bank. Forecast the
    // changing thrust couple from the current engine states only.
    auto ahead=*this;
    ahead.advance_engines(0.,.35);
    const double upcoming=std::atan(-1.85*ahead.propulsion().yaw/(p.span*p.mass*g));
    const double target=tilt+(upcoming-tilt)/(.35*2.55);
    const double rate=rollRate_*rad;
    const double yaw=-moment/(airframes[type_].yaw*5.2)-g*(std::tan(bank*rad)+rate/5.2)/speed
                     +authority*.055*rate;
    return {0.,0.,std::clamp(target/(bank_limit()*rad*authority),-1.,1.),false,
            std::clamp(yaw/(7.*rad*authority),-1.,1.)};
}

bool FixedWing::split_state() const{
    if(selected_ || (grounded && yawRate_!=0.))return true;
    for(int i=0;i<engine_count();++i){
        const auto& e=engines_[i];
        if(e.offline || e.windmill!=0. || e.spool!=thrust_)return true;
    }
    return false;
}

void FixedWing::set_wind(double east,double north){
    const double magnitude=std::hypot(east,north);
    require(magnitude<=maxWind);
    wind_={east,0.,-north};
}

void FixedWing::update_wind(double east,double north){
    if(east==wind_.x && north==-wind_.z)return;
    const auto inertial=velocity();
    set_wind(east,north);
    if(grounded || failed)return;
    const auto air=inertial-wind_;
    speed=std::hypot(air.x,air.z);
    airSlip_=speed>0.?std::clamp(std::atan2(math::dot(air,right(heading)),math::dot(air,forward(heading)))/rad,
                                 -180.,180.):0.;
}

math::Vec3 FixedWing::velocity() const{
    if(failed) return {};
    if(grounded) return forward(heading)*speed+right(heading)*wheelSide_;
    return forward(heading+airSlip_)*speed+wind_+math::Vec3{0.,vertical,0.};
}

double FixedWing::ground_speed() const{
    const auto v=velocity();
    return std::hypot(v.x,v.z);
}

double FixedWing::track() const{
    const auto v=velocity();
    if(std::hypot(v.x,v.z)<1.e-7) return heading;
    return turn_heading(std::atan2(v.x,-v.z)/rad);
}

double FixedWing::heading_for_track(double course) const{
    require(std::isfinite(course));
    course=turn_heading(course);
    if(grounded || failed || speed<1.e-7) return course;
    const double crosswind=math::dot(wind_,right(course));
    return turn_heading(course-std::asin(std::clamp(crosswind/speed,-1.,1.))/rad-airSlip_);
}

double FixedWing::true_speed() const{
    if(failed) return 0.;
    if(!grounded) return std::hypot(speed,vertical);
    const auto air=velocity()-wind_;
    return std::hypot(air.x,air.z);
}

double FixedWing::equivalent_speed() const{
    const double tas=true_speed();
    return air_at(position.y,tas).equivalent_speed(tas);
}

double FixedWing::attack() const{
    if(grounded || failed)return pitch;
    const auto frame=aircraft::Frame::at({bank*rad,pitch*rad,heading*rad});
    return aircraft::Flow::at(frame,velocity()-wind_).alpha/rad;
}

double FixedWing::beta() const{
    if(failed)return 0.;
    const auto frame=aircraft::Frame::at({bank*rad,pitch*rad,heading*rad});
    return aircraft::Flow::at(frame,velocity()-wind_).beta/rad;
}

double FixedWing::bank_limit() const{return fleet[type_].bankLimit;}

double FixedWing::neutral_alpha() const{
    auto p=fleet[type_];p.mass=mass().kg;
    const double tas=true_speed();
    return trim_alpha(p,air_at(position.y,tas),tas,bank,flaps);
}

bool FixedWing::set_gear_mode(int mode){
    if(mode< -1||mode>1||failed||(grounded&&mode==0))return false;
    gearMode_=mode;return true;
}
void FixedWing::set_flap_mode(int mode){
    require(mode>=-1 && mode<=2);
    flapMode_=mode;
}

WingLoads FixedWing::wing_loads(double terrainHeight,bool neutralRoll) const{
    require(std::isfinite(terrainHeight));
    if(failed)return {};
    const auto& p=fleet[type_];
    const double tas=grounded?std::max(0.,speed-math::dot(wind_,forward(heading))):true_speed();
    const auto body=aircraft::Frame::at({bank*rad,pitch*rad,heading*rad});
    const auto local=grounded?math::Vec3{tas*std::cos(pitch*rad),0.,tas*std::sin(pitch*rad)}:
                              body.local(velocity()-wind_);
    const auto rates=grounded?math::Vec3{}:math::Vec3{rollRate_*rad,pitchRate_*rad,yawRate_*rad};
    return aerodynamic(p,air_at(position.y,tas),local,rates,mass().cg,gear,flaps,spoiler_,
                       ground_factor(p,jets[type_],position.y-terrainHeight),
                       neutralRoll?0.:surfaces_.aileron*jets[type_].clRoll*(p.fighter?.80:1.)).panels;
}

bool FixedWing::stalled() const{
    if(grounded || failed) return false;
    const auto& p=fleet[type_];
    const double rate=std::hypot(speed,vertical);
    const auto air=air_at(position.y,rate);
    const double capacity=.5*air.density*rate*rate*p.area*ceiling(p,flaps)*std::cos(bank*rad);
    return capacity<.96*mass().kg*g || wing_loads().separated()>=.20;
}

void FixedWing::impact(){
    speed=vertical=throttle=thrust_=wheelSide_=airSlip_=0.;
    pitchRate_=rollRate_=yawRate_=pedal_=spoiler_=0.;
    initialize_engines();
    armed_=protected_=false;heat_=0.;
    failed=true;
    departing_=approach_=false;groundLockout_=0.;
}

void FixedWing::fail(double terrainHeight){
    position.y=terrainHeight;
    grounded=true;
    impact();
}

void FixedWing::step(FlightInput input,double dt,double terrainHeight,bool runway){
    if(failed || dt==0.) return;
    require(std::isfinite(dt) && dt>0. && dt<=.25 && std::isfinite(terrainHeight) && std::isfinite(input.filmMM) && input.filmMM>=0.);
    input.power=axis(input.power);input.pitch=axis(input.pitch);input.roll=axis(input.roll);input.rudder=axis(input.rudder);
    const auto count=int(std::ceil(dt/maxStep));
    const double slice=dt/count;
    for(int i=0;i<count && !failed;++i) integrate(input,slice,terrainHeight,runway);
}

void FixedWing::integrate(FlightInput input,double dt,double terrainHeight,bool runway){
    auto p=fleet[type_];
    const auto& d=jets[type_];
    const auto& ref=airframes[type_];
    advance_engines(input.power,dt);
    pedal_=move_toward(pedal_,input.rudder,dt*2.4);
    spoiler_=move_toward(spoiler_,input.brake?1.:0.,dt*(input.brake?1.7:1.1));
    groundLockout_=std::max(0.,groundLockout_-dt);
    const double height=position.y-terrainHeight;
    // During the roll, lift is driven by the oncoming along-body airflow. The wheels
    // constrain crosswind drift; in flight the full air-relative velocity drives the wing.
    const double rollAirspeed=std::max(0.,speed-math::dot(wind_,forward(heading)));
    const double airspeed=grounded?rollAirspeed:true_speed();
    const auto air=air_at(position.y,airspeed);
    const double limit=thrust_limit(p,air);
    advance_reheat(air.mach,dt);
    const double extra=augmentation(p,air,limit);
    burned_=std::min(dispatch_.fuel(),burned_+dt*fuel_flow(limit,extra));
    if(starved()){
        armed_=false;
        for(auto& engine:engines_)engine.reheat=0.;
    }
    const auto m=mass();
    p.rotate*=std::sqrt(m.kg/p.mass);
    p.mass=m.kg;
    const double indicated=air.equivalent_speed(airspeed);
    const double authority=std::clamp(indicated/(p.rotate*.83),0.,1.);
    const auto engines=propulsion(limit,.5*air.density*airspeed*airspeed,extra);
    const double power=engines.net();
    const double proximity=ground_factor(p,d,height);
    const double qS=.5*air.density*airspeed*airspeed*p.area;
    const double chord=p.area/p.span;
    const double halfSpeed=.5/std::max(20.,airspeed);
    // A slower high-lift mechanism must not make the trim response
    // instantaneous. Keep the original limit for faster mechanisms.
    const double trimStep=dt*std::min(.116,.88*travel::flapRate(type_,.215));
    const auto groundRotation=[&](double target){
        // Residual nose-down moment until the stabilizer catches flap travel.
        flapTrim_=ActuatorTravel::step(flapTrim_,flaps,trimStep);
        // On the runway the nose also settles under the support and weight
        // moment, even when the tail loses aerodynamic authority.
        const double scale=qS*chord/m.iyy;
        // During rotation the main gear is the pivot. A forward load adds
        // a nose-down weight moment. On all wheels the nose strut reacts it.
        cgTrim_=move_toward(cgTrim_,0.,dt*.10);
        const double bias=target>0.?-m.cg*p.mass*g/std::max(qS*chord,1.):0.;
        const double settle=target==0. ? .22*(1.-authority) : 0.;
        rotate_axis(pitch,pitchRate_,target,9.,scale+settle,
                    .52,17.*chord*halfSpeed,bias,0.,12.,dt);
    };
    const auto move_horizontal=[&]{
        const auto v=velocity();
        position.x+=v.x*dt;
        position.z+=v.z*dt;
    };

    if(grounded){
        if(!runway){fail(terrainHeight);return;}
        position.y=terrainHeight;
        vertical=bank=0.;
        gear=ActuatorTravel::step(gear,1.,dt*travel::gearRate(type_,.85));
        flaps=ActuatorTravel::step(flaps,flapMode_<0?1.:.5*flapMode_,dt*travel::flapRate(type_,.58));
        surfaces_.aileron=input.roll;surfaces_.elevator=input.pitch;surfaces_.rudder=pedal_;
        const double automatic=throttle>=.85 && indicated>=p.rotate*.93?.82:0.;
        const double demand=std::abs(input.pitch)>.01?input.pitch:automatic;
        const double rotation=std::clamp((indicated/p.rotate-.73)/.27,0.,1.);
        const double targetPitch=groundLockout_>0. || input.brake?0.:std::max(0.,demand)*(p.prop?9.:11.)*rotation;
        groundRotation(targetPitch);
        const auto forces=aerodynamic(p,air,{airspeed*std::cos(pitch*rad),0.,airspeed*std::sin(pitch*rad)},
                                      {},m.cg,gear,flaps,spoiler_,proximity,surfaces_.aileron*d.clRoll*(p.fighter?.80:1.));
        // Wheel braking is limited by weight still on the gear. Spoilers
        // progressively restore tire load after touchdown.
        const double load=std::clamp(1.-(forces.lift+power*std::sin(pitch*rad))/(p.mass*g),0.,1.);
        // Game estimate. Tire grip recovers at low speed. No certification data.
        const auto wet=runway?std::clamp(input.filmMM/2.,0.,1.):0.;
        const auto slip=wet*std::clamp(speed/64.,0.,1.);
        const auto wetGrip=1.-.47*slip;
        const double rolling=(.18+.073*slip+(input.brake?5.3*wetGrip:0.))*load;
        speed=std::max(0.,speed+dt*((power*std::cos(pitch*rad)-forces.drag)/p.mass-rolling));
        // Wheel contact damps differential thrust; the wheels cannot pivot in place.
        const double grip=std::min(1.,speed/8.);
        const double tireTime=.44+.38*std::min(1.,speed/70.);
        const double equilibrium=engines.yaw/m.izz/rad*tireTime*grip;
        yawRate_+= (equilibrium-yawRate_)*(-std::expm1(-dt/tireTime));
        if(speed==0. || std::abs(yawRate_)<1.e-11)yawRate_=0.;
        const double steer=std::clamp(input.roll+pedal_,-1.,1.)*(speed>0.?26.*std::min(speed/9.,1.)/(1.+speed/32.):0.);
        heading=turn_heading(heading+dt*(steer+yawRate_*grip));
        wheelSide_=move_toward(wheelSide_,0.,dt*(input.brake?6.:4.)*wetGrip);
        move_horizontal();
        // The wheel plane releases when aerodynamic and thrust support outweigh gravity.
        const double upward=(forces.lift+power*std::sin(pitch*rad))/p.mass-g;
        if(!input.brake && groundLockout_==0. && speed>15. && pitch>3. && upward>.12){
            const auto departure=velocity()-wind_;
            speed=std::hypot(departure.x,departure.z);
            airSlip_=std::atan2(math::dot(departure,right(heading)),math::dot(departure,forward(heading)))/rad;
            wheelSide_=0.;
            grounded=false;departing_=true;approach_=false;launchHeight_=terrainHeight;
            vertical=upward*dt;
            position.y+=vertical*dt;
        }
        return;
    }

    const double relativeClimb=position.y-launchHeight_;
    if(departing_ && (relativeClimb>=(p.fighter?620.:105.) || input.pitch<-.25 || throttle<.35)) departing_=false;
    if(!departing_ && height<340. && vertical<-.45 && indicated<130.) approach_=true;
    if(height>475. || (vertical>2. && throttle>.7)) approach_=false;
    const bool gearDesired=gearMode_<0?(approach_ || (departing_ && relativeClimb<30.)):gearMode_==1;
    const bool flapsDesired=approach_ || (departing_ && (relativeClimb<75. || indicated<p.rotate*1.19));
    gear=ActuatorTravel::step(gear,gearDesired?1.:0.,dt*travel::gearRate(type_,.32));
    flaps=ActuatorTravel::step(flaps,flapMode_<0?(flapsDesired?1.:0.):.5*flapMode_,dt*travel::flapRate(type_,.215));
    // Preserve the air-relative world vector independently of the turning nose.
    const math::Vec3 relative=forward(heading+airSlip_)*speed+math::Vec3{0.,vertical,0.};
    const math::Vec3 angles{bank*rad,pitch*rad,heading*rad};
    const auto body=aircraft::Frame::at(angles);
    const auto flow=aircraft::Flow::at(body,relative);
    const math::Vec3 omega{rollRate_*rad,pitchRate_*rad,yawRate_*rad};
    const double gamma=std::atan2(vertical,std::max(0.,speed))/rad;
    const double neutral=trim_alpha(p,air,airspeed,bank,flaps);
    double pathAngle=input.pitch*(input.pitch>=0.?(p.fighter?22.:15.):10.);
    if(departing_)pathAngle=std::max(pathAngle,p.fighter?11.:6.5);
    if(approach_ && runway && height<18. && input.pitch<=.01 && input.pitch>-.24 && indicated>=p.rotate*.79)
        pathAngle=std::clamp(pathAngle,-1.68,-1.38-.16*std::clamp(height/18.,0.,1.));
    const double control=std::clamp((pathAngle-gamma)*.74,-11.,12.);
    // Keep the long tail clear while the main wheels are just leaving the ground.
    const double upper=(p.prop && departing_)?std::clamp(8.25+1.8*relativeClimb,8.25,28.):28.;
    const double desiredPitch=std::clamp(gamma+neutral+control,-24.,upper);
    flapTrim_=ActuatorTravel::step(flapTrim_,flaps,trimStep);

    // Automatic coordination and the flare request rates. The same bounded
    // yaw moment must accelerate the fin in manual and assisted modes.
    const double yawHeight=std::clamp(-vertical*3.1,4.5,6.5);
    const bool decrab=runway && approach_ && height<yawHeight && std::abs(bank)<9. &&
        std::abs(input.roll)<.12 && speed>p.rotate*.75 && vertical<.5 &&
        std::abs(airSlip_)<=17. && std::abs(pedal_)<.01 && input.rudder==0.;
    // Feed forward the change of coordinated turn rate over the yaw servo
    // time constant. Without this the fin lags a rolling departure or recovery.
    const double lead=body.angle_rates(omega).x/(5.2*body.cb*body.cb);
    const double coordinator=g*(std::tan(bank*rad)+lead)/std::max(25.,speed);
    const double desiredYaw=decrab?std::clamp(2.3*std::remainder(track()-heading,360.),-8.,8.)*rad:
         coordinator+authority*(std::clamp(.90*flow.beta,-5.*rad,5.*rad)-.055*omega.x+pedal_*7.*rad);
    const auto demand=body.body_rates({
        std::clamp(2.55*(input.roll*p.bankLimit*authority-bank),-p.roll,p.roll)*rad,
        std::clamp(2.55*(desiredPitch-pitch),-12.,12.)*rad,desiredYaw});
    const mechanics::BodyMass massFrame{m.kg,{m.ixx,m.iyy,m.izz}};
    const double wing=qS*p.span,tail=qS*chord;
    const auto response=[](double error,double scale,double bound,double gain){
        return std::clamp(gain*error/std::max(scale,.001),-bound,bound);
    };
    const double rollControl=response(demand.x-omega.x,wing/ref.roll,d.clRoll,6.4);
    const double pitchControl=response(demand.y-omega.y,tail/ref.pitch,.52,6.4);
    const double yawControl=response(demand.z-omega.z,wing/ref.yaw,.085,5.2);
    surfaces_.aileron=rollControl/d.clRoll;
    surfaces_.elevator=pitchControl/.52;surfaces_.rudder=yawControl/.085;
    // Only differential stabilators add a separate rolling couple.
    const double tailShare=p.fighter?.20:0.;
    const auto forces=aerodynamic(p,air,body.local(relative),omega,m.cg,gear,flaps,spoiler_,proximity,
                                  rollControl*(1.-tailShare));
    const double lateral=std::sin(flow.beta);
    const double rollMoment=wing*rollControl*tailShare+forces.panels.roll;
    const double cm=pitchControl-(9.+8.*fit(p).tailPitch)*chord*halfSpeed*omega.y+d.cmFlap*(flapTrim_-flaps);
    const double cn=yawControl+(.047+.55*fit(p).tailYaw)*lateral-(.14+1.5*fit(p).tailYaw)*p.span*halfSpeed*omega.z;
    const double side=-qS*(.185*lateral+1.85*yawControl);
    const auto aero=body.world(forces.panels.force)+flow.side*side;
    // Translate the aerodynamic resultant to the current CG via (-cg,0,0) x F.
    const auto cgMoment=mechanics::Loads::moment({-m.cg,0.,0.},body.local(aero));
    const double pitchMoment=forces.panels.pitch+cgMoment.y;
    const double trimGoal=std::clamp(-pitchMoment/std::max(tail,1.),-.40,.40);
    cgTrim_=move_toward(cgTrim_,trimGoal,dt*.045);
    mechanics::Loads applied;
    applied.add(aero,{rollMoment,tail*(cm+cgTrim_)+pitchMoment,wing*cn+forces.panels.yaw});
    applied.add(body.nose*power,{0.,0.,engines.yaw});
    applied.add({},{0.,0.,cgMoment.z});
    const auto motion=massFrame.step({relative,omega},applied,{0.,-g,0.},dt);
    const auto next=motion.omegaBody;
    const auto rates=body.angle_rates((omega+next)*.5);
    bank=std::clamp(bank+rates.x*dt/rad,-p.bankLimit,p.bankLimit);
    pitch=std::clamp(pitch+rates.y*dt/rad,-24.,28.);
    heading=turn_heading(heading+rates.z*dt/rad);
    auto limited=next;
    if(std::abs(bank)==p.bankLimit || pitch==-24. || pitch==28.){
        const auto updated=aircraft::Frame::at({bank*rad,pitch*rad,heading*rad});
        auto euler=updated.angle_rates(next);
        if(std::abs(bank)==p.bankLimit && euler.x*bank>0.)euler.x=0.;
        if((pitch==-24.||pitch==28.) && euler.y*pitch>0.)euler.y=0.;
        limited=updated.body_rates(euler);
    }
    rollRate_=std::clamp(limited.x/rad,-2.*p.roll,2.*p.roll);
    pitchRate_=std::clamp(limited.y/rad,-24.,24.);
    yawRate_=std::clamp(limited.z/rad,-30.,30.);

    // The thrust line rotates with the body. Tail side force acts opposite
    // the yaw moment. Gravity is applied only once in world coordinates.
    const auto airNext=motion.velocityWorld;
    speed=std::min(p.fighter?1050.:360.,std::hypot(airNext.x,airNext.z));
    airSlip_=speed>1.e-9?std::remainder(std::atan2(airNext.x,-airNext.z)/rad-heading,360.):0.;
    // Suppress round-off from projecting a straight heading through atan2.
    if(std::abs(airSlip_)<1.e-11)airSlip_=0.;
    vertical=std::clamp(airNext.y,-180.,150.);
    move_horizontal();
    position.y+=vertical*dt;
    if(position.y>terrainHeight) return;
    const auto contact=velocity();
    const double along=math::dot(contact,forward(heading)),cross=math::dot(contact,right(heading));
    if(!runway || gear<.92 || vertical< -5.6 || std::abs(bank)>12. || pitch< -8. || pitch>14. ||
       indicated>p.rotate*1.75 || along<0. || std::abs(cross)>maxWheelSide){
        fail(terrainHeight);
        return;
    }
    position.y=terrainHeight;
    speed=along;wheelSide_=cross;airSlip_=0.;
    vertical=bank=pitchRate_=rollRate_=yawRate_=0.;
    grounded=true;
    departing_=approach_=false;
    groundLockout_=1.1;
}

std::string FixedWing::encode() const{return encode_version(gearMode_>=0?10:dispatch_.potableMg?9:8);}

std::string FixedWing::encode_version(int version) const{
    std::string value=version==1?"FW1":version==2?"FW2":version==3?"FW3":version==4?"FW4":version==5?"FW5":version==6?"FW6":version==7?"FW7":version==8?"FW8":version==9?"FW9":"FW10";
    append(value,type_);append(value,int(grounded));append(value,int(failed));
    append(value,int(departing_));append(value,int(approach_));
    for(double field:{position.x,position.y,position.z,speed,vertical,heading,pitch,bank,
                      throttle,gear,flaps,thrust_,groundLockout_,launchHeight_}) append(value,field);
    if(version>=2) for(double field:{wind_.x,-wind_.z,airSlip_,wheelSide_}) append(value,field);
    if(version>=3) for(double field:{pitchRate_,rollRate_,spoiler_,flapTrim_}) append(value,field);
    if(version>=4) for(double field:{yawRate_,pedal_}) append(value,field);
    if(version>=5){
        append(value,selected_);
        for(int i=0;i<engine_count();++i){
            const auto& e=engines_[i];
            append(value,e.lever);append(value,e.spool);append(value,e.windmill);append(value,int(e.offline));
        }
    }
    if(version>=6){
        append(value,dispatch_.front);append(value,dispatch_.rear);
        for(double field:{dispatch_.frontHold,dispatch_.rearHold,dispatch_.centre,dispatch_.wings,burned_,cgTrim_})
            append(value,field);
    }
    if(version>=7){
        append(value,flapMode_);
        append(value,surfaces_.aileron);append(value,surfaces_.elevator);append(value,surfaces_.rudder);
        for(double phase:surfaces_.phase)append(value,phase);
    }
    if(version>=8){
        append(value,int(armed_));append(value,int(protected_));append(value,heat_);
        append(value,engines_[0].reheat);append(value,engines_[1].reheat);
    }
    if(version>=9)append(value,dispatch_.potableMg);
    if(version>=10)append(value,gearMode_);
    return value;
}

void FixedWing::decode(const std::string& text){
    require(!text.empty() && text.size()<=1024);
    Fields fields{text};
    const auto version=fields.next();
    const bool legacy=version=="FW1";
    const bool selector=version=="FW10";
    const bool potable=selector||version=="FW9";
    const bool augmented=potable||version=="FW8";
    const bool controls=augmented || version=="FW7";
    const bool loaded=controls || version=="FW6";
    const bool individual=loaded || version=="FW5";
    require(legacy || version=="FW2" || version=="FW3" || version=="FW4" || individual);
    FixedWing next;
    next.type_=fields.read<int>();
    require(next.type_>=0 && next.type_<(loaded?aircraftCount:2));
    next.grounded=fields.flag();next.failed=fields.flag();
    next.departing_=fields.flag();next.approach_=fields.flag();
    const auto bounded=[&](double low,double high){
        const double value=fields.read<double>();
        require(value>=low && value<=high);
        return value;
    };
    next.position={bounded(-1.e9,1.e9),bounded(-1.e6,1.e6),bounded(-1.e9,1.e9)};
    // The integration cap depends on the type and format. Re-expressing it
    // between two opposing 30 m/s winds can add another 60 m/s until step().
    next.speed=bounded(0.,legacy||next.grounded?360.:(augmented && interceptor(next.type_)?1050.:360.)+2.*maxWind+1.e-9);next.vertical=bounded(-180.,150.);
    next.heading=bounded(0.,360.);next.pitch=bounded(-24.,28.);next.bank=bounded(-next.bank_limit(),next.bank_limit());
    next.throttle=bounded(0.,1.);next.gear=bounded(0.,1.);next.flaps=bounded(0.,1.);next.thrust_=bounded(0.,1.);
    next.groundLockout_=bounded(0.,1.1);next.launchHeight_=bounded(-1.e6,1.e6);
    if(!legacy){
        const double east=bounded(-maxWind,maxWind),north=bounded(-maxWind,maxWind);
        next.set_wind(east,north);
        next.airSlip_=bounded(-180.,180.);next.wheelSide_=bounded(-maxWheelSide,maxWheelSide);
    }
    require(next.heading<360.);
    if(version=="FW3" || version=="FW4" || individual){
        next.pitchRate_=bounded(-24.,24.);
        next.rollRate_=bounded(-2.*fleet[next.type_].roll,2.*fleet[next.type_].roll);
        next.spoiler_=bounded(0.,1.);next.flapTrim_=bounded(0.,1.);
        require(!next.grounded || next.rollRate_==0.);
        require(!next.failed || (next.pitchRate_==0. && next.rollRate_==0. && next.spoiler_==0.));
    }else next.flapTrim_=next.flaps;
    if(version=="FW4" || individual){
        next.yawRate_=bounded(-30.,30.);next.pedal_=bounded(-1.,1.);
        require(!next.grounded || next.yawRate_==0. || individual);
        require(!next.failed || (next.yawRate_==0. && next.pedal_==0.));
    }
    next.initialize_engines();
    if(individual){
        next.selected_=fields.read<int>();
        require((!next.failed || loaded) && next.selected_>=0 && next.selected_<=next.engine_count());
        for(int i=0;i<next.engine_count();++i){
            auto& e=next.engines_[i];
            e.lever=bounded(0.,1.);e.spool=bounded(0.,1.);e.windmill=bounded(0.,1.);e.offline=fields.flag();
            require(next.selected_ || e.lever==next.throttle);
        }
        require(next.mean(&JetEngine::lever)==next.throttle && next.mean(&JetEngine::spool)==next.thrust_ && (loaded || next.split_state()));
        if(next.failed)require(!next.split_state());
    }
    next.dispatch_=airframe(next.type_).standard;
    if(loaded){
        auto& sheet=next.dispatch_;
        sheet.front=fields.read<int>();sheet.rear=fields.read<int>();
        sheet.frontHold=fields.read<double>();sheet.rearHold=fields.read<double>();
        sheet.centre=fields.read<double>();sheet.wings=fields.read<double>();
        if(!potable)require(valid_load(next.type_,sheet));
        next.burned_=bounded(0.,sheet.fuel());
        next.cgTrim_=bounded(-.40,.40);
    }
    if(controls){
        next.set_flap_mode(fields.read<int>());
        auto& s=next.surfaces_;
        s.aileron=bounded(-1.,1.);s.elevator=bounded(-1.,1.);s.rudder=bounded(-1.,1.);
        for(int i=0;i<4;++i){
            s.phase[i]=bounded(0.,1.);
            require(s.phase[i]<1. && (i<next.engine_count() || s.phase[i]==0.));
        }
    }
    if(augmented){
        next.armed_=fields.flag();next.protected_=fields.flag();
        next.heat_=bounded(0.,1.);
        for(int i=0;i<2;++i){
            auto& e=next.engines_[i];
            e.reheat=bounded(0.,1.);
            require(!e.reheat || (interceptor(next.type_) && !next.failed && !next.starved() && !e.offline));
        }
        require(!next.armed_ || (interceptor(next.type_) && !next.failed && !next.starved()));
        require(!next.heat_ || (interceptor(next.type_) && !next.failed));
        require(next.protected_?next.heat_>.45:next.heat_<1.);
    }
    if(potable){
        next.dispatch_.potableMg=fields.read<std::int64_t>();
        require(next.dispatch_.potableMg>=(selector?0:1)&&valid_load(next.type_,next.dispatch_));
    }
    if(selector){
        next.gearMode_=fields.read<int>();
        require(next.gearMode_==1||next.gearMode_==0);
    }
    require(next.grounded ? (next.vertical==0. && !next.departing_ && !next.approach_) : next.groundLockout_==0.);
    require(!next.grounded || next.failed || next.bank==0.);
    require(next.grounded ? next.airSlip_==0. : next.wheelSide_==0.);
    require(!next.failed || ((!legacy || next.grounded) && next.speed==0. && next.vertical==0. &&
            next.throttle==0. && next.thrust_==0. && next.airSlip_==0. && next.wheelSide_==0. &&
            !next.departing_ && !next.approach_ && next.groundLockout_==0.));
    require(!next.departing_ || !next.approach_);
    require(next.encode_version(legacy?1:version=="FW2"?2:version=="FW3"?3:version=="FW4"?4:selector?10:potable?9:augmented?8:controls?7:loaded?6:5)==text);
    // FW3 saved Euler rates and had no yaw state. Preserve its attitude
    // derivative, assuming zero initial heading rate.
    if(version=="FW3" && !next.failed && !next.grounded){
        next.yawRate_=-std::sin(next.bank*rad)*next.pitchRate_;
        next.pitchRate_=std::cos(next.bank*rad)*next.pitchRate_;
    }
    *this=next;
}
}
