#include "Physics/Rigid.hpp"
#include <cmath>
#include <algorithm>
#include <stdexcept>

namespace ge::physics {
using namespace math;
namespace {
constexpr Vec3 up{0,1,0};
constexpr double bed=-5.6;
constexpr double restitution=.12;
Vec3 at(Particle p,double t,double g) {return p.p+p.v*t-up*(.5*g*t*t);}
void free_step(Particle& p,double t,double g){
    p.p=at(p,t,g);p.v.y-=g*t;p.angle+=p.spin*t;
}
void support(Particle& p,double plane,double dt,double g){
    // A unilateral support constraint, with a Coulomb bound on tangential velocity.
    if(p.p.y>plane+1.e-7 || p.v.y>0){p.resting=0;return;}
    p.p.y=plane;
    if(p.v.y<-.55) { p.v.y*=-restitution;p.resting=0;return; }
    p.v.y=0;
    double speed=length(p.v);
    if(speed>0) p.v=p.v*std::max(0.,1-.76*g*dt/speed);
    p.spin*=std::exp(-8*dt);
    if(length(p.v)<.012 && std::abs(p.spin)<.05){
        p.v={};p.spin=0;++p.resting;
    }else p.resting=0;
}
void release(State& s){
    auto& t=s.bridge.deck;
    const auto q=Quaternion::axis_angle(up,t.yaw);
    const auto width=t.size.x*.3/s.boards.size();
    for(unsigned i=0;i<s.boards.size();++i){
        auto& b=s.boards[i];
        double k=i-5.5;
        b.p=t.position+q.rotate({width*k,t.size.y*.25,0});
        b.v=q.rotate({.36*k,-1.3-.24*(i%4),2.*sin(84.2*i)});
        b.angle=t.yaw; b.spin=2.8*sin(3.2+i*4.16);
    }
}
}
State initial(const scene::Snapshot& snapshot){
    State state{};
    for(auto& r:snapshot.objects) if(r.kind==scene::Kind::boulder){
        if(state.rock_id) throw std::invalid_argument("Valley scenario expects a single boulder");
        auto& target=snapshot.get(r.target);
        if(target.kind!=scene::Kind::bridge) throw std::invalid_argument("boulder target must be a bridge");
        if(r.transform.size.x!=r.transform.size.y || r.transform.size.z!=r.transform.size.y)
            throw std::invalid_argument("sphere collider requires uniform size");
        state.rock_id=r.id;
        state.rock.p=r.transform.position;state.rock.v=r.body.velocity;
        state.rock.spin=0;
        state.mass=r.body.mass;state.radius=r.transform.size.y*.5;
        state.bridge={target.transform,target.body.strength,r.target};
    }
    if(!state.rock_id) throw std::invalid_argument("no boulder in valley");
    return state;
}
Vec3 plank_size(const Support& bridge){
    Vec3 d=bridge.deck.size;
    return {d.x*.3/12*.95,d.y*.42,d.z};
}
Contact RigidSolver::integrate(State& s,Profile params) const{
    double dt=params.step,g=params.gravity;
    if(!(dt>0 && dt<=.1 && g>0 && std::isfinite(g))) throw std::invalid_argument("invalid simulation step");
    if(s.broken) for(auto& b:s.boards) if(!b.asleep()){
        free_step(b,dt,g);
        support(b,bed+plank_size(s.bridge).y*.5,dt,g);
    }
    auto& ball=s.rock;
    if(ball.asleep()) return {};
    const auto& t=s.bridge.deck;
    const double plane=t.position.y+t.size.y*.5+s.radius;
    double dy=ball.p.y-plane;
    // Exact descending root against the finite top plane, including fast crossings.
    // Use the conjugate form for a descending body close to the surface.
    if(dy>=-1e-8){
        dy=std::max(0.,dy);
        double v=ball.v.y,root=std::sqrt(v*v+2*g*dy);
        double toi=v<0?2*dy/(root-v):(v+root)/g;
        if(toi<=dt){
            auto hit=at(ball,toi,g);
            const auto axis=Quaternion::axis_angle(up,t.yaw);
            auto local=axis.inverse().rotate(hit-t.position);
            bool center=std::abs(local.x)<.15*t.size.x;
            if(std::abs(local.z)<=.5*t.size.z && std::abs(local.x)<=.5*t.size.x && !(s.broken && center)){
                free_step(ball,toi,g);
                ball.p.y=plane;
                double impulse=s.mass*root*(1+restitution);
                s.peak_impulse=std::max(s.peak_impulse,impulse);
                Contact contact{impulse,toi,hit-up*s.radius};
                if(center && impulse>s.bridge.limit){
                    contact.fracture=true; s.broken=true;
                    release(s);
                    // Lost bending capacity caps the vertical impulse. Broken planks dissipate lateral motion.
                    ball.v.y+=s.bridge.limit/s.mass;
                    ball.v.x*=.09;ball.v.z*=.09;
                    free_step(ball,dt-toi,g);
                }else{
                    if(root>.55){
                        ball.v.y=root*restitution; ball.v.x*=.35;ball.v.z*=.35;
                        ball.resting=0;free_step(ball,dt-toi,g);
                    }else{
                        ball.v.y=0;
                        ball.p=ball.p+ball.v*(dt-toi);
                        support(ball,plane,dt,g);
                    }
                }
                return contact;
            }
        }
    }
    free_step(ball,dt,g);
    support(ball,bed+s.radius,dt,g);
    return {};
}
}
