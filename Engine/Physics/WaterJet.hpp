#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace ge::physics::water {
// Uniform gravity, downward emitter, flat receiving surface. The valve controls
// discharge at the source. Packets already in flight keep their launch speed.
struct JetProfile {
    double drop;                // metres
    double speed;               // initial downward component, m/s
    double openRate,closeRate;  // full scale per second
    double valveRate=5.12,impactRate=5.25,wetRate=.39,dryRate=.11;
    double gravity=9.81;
};

class WaterJet {
public:
    static constexpr int hz=120, capacity=hz+2;
    struct State {
        bool on{};
        double valve{},flow{},impact{},wet{},fraction{};
        std::array<double,capacity> packets{}; // newest first
        bool operator==(const State&)const=default;
    };
    explicit WaterJet(JetProfile p):p_(p){
        for(double v:{p.drop,p.speed,p.openRate,p.closeRate,p.valveRate,p.impactRate,p.wetRate,p.dryRate,p.gravity})
            if(!std::isfinite(v)||v<=0.)throw std::invalid_argument("invalid jet profile");
        // Rationalised positive root, including the short-drop case.
        flight_=2.*p.drop/(p.speed+std::sqrt(p.speed*p.speed+2.*p.gravity*p.drop));
        if(!(flight_>0.&&flight_<=1.))throw std::invalid_argument("water flight outside packet history");
    }
    double flight()const{return flight_;}
    double fall(double age)const{
        if(!std::isfinite(age))throw std::invalid_argument("invalid packet age");
        const double t=std::clamp(age,0.,flight_);
        return (p_.speed+.5*p_.gravity*t)*t;
    }
    double discharge(double age)const{
        if(!(age>=0.&&age<=flight_))return 0.;
        const double sample=age*hz;
        const auto i=static_cast<int>(sample);
        return std::lerp(s_.packets[i],s_.packets[i+1],sample-i);
    }
    const State& state()const{return s_;}
    void restore(const State& state){
        auto unit=[](double x){return x>=0.&&x<=1.;};
        if(!unit(state.valve)||!unit(state.flow)||!unit(state.wet)||!unit(state.impact)||
           !(state.fraction>=0.&&state.fraction<1.)||state.packets[0]!=state.flow||
           !std::all_of(state.packets.begin(),state.packets.end(),unit))
            throw std::invalid_argument("invalid water jet state");
        s_=state;
    }
    void set(bool open){s_.on=open;}
    bool active()const{
        return s_.on||s_.flow>0.||s_.wet>0.||s_.valve>0.||s_.impact>0.||
            std::any_of(s_.packets.begin(),s_.packets.end(),[](double v){return v>0.;});
    }
    void advance(double dt){
        if(!(dt>=0.&&dt<=1.))throw std::invalid_argument("invalid water step");
        if(!active())return;
        const double ticks=dt*hz+s_.fraction;
        const int count=static_cast<int>(ticks+1.e-10);
        s_.fraction=std::max(0.,ticks-count);
        for(int i=0;i<count;++i){
            auto move=[](double& value,double goal,double rate){
                value+=std::clamp(goal-value,-rate/hz,rate/hz);
            };
            move(s_.valve,double(s_.on),p_.valveRate);
            move(s_.flow,double(s_.on),s_.on?p_.openRate:p_.closeRate);
            std::move_backward(s_.packets.begin(),s_.packets.end()-1,s_.packets.end());
            s_.packets[0]=s_.flow;
            const double arriving=discharge(flight_);
            move(s_.impact,arriving,p_.impactRate);
            move(s_.wet,arriving>.25?1.:0.,arriving>.25?p_.wetRate:p_.dryRate);
        }
    }
private:
    JetProfile p_;
    State s_;
    double flight_{};
};
}
