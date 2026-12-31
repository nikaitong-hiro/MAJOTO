#include "Physics/FreeAssembly.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace ge::physics {
namespace {
using V3=math::Vec3;
double norm(V3 p){return std::sqrt(dot(p,p));}
V3 normalized(V3 p){return p*(1./norm(p));}
bool valid(V3 p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);}
bool deck(V3 p,const FreeAssembly::Floor& s){
    auto d=p-s.deckCentre;
    return s.deckHalf.x>0.&&s.deckHalf.z>0.&&std::abs(d.x)<=s.deckHalf.x&&std::abs(d.z)<=s.deckHalf.z;
}
}
FreeAssembly FreeAssembly::fit(std::span<const V> points,math::Bounds core,double m){
    auto size=core.max-core.min;
    if(!valid(size)||std::min({size.x,size.y,size.z})<=1.e-5||!(m>0.)||!std::isfinite(m)||points.empty())
        throw std::invalid_argument("assembly dimensions or mass");
    FreeAssembly body;
    body.mass=m;body.centre=(core.max+core.min)*.5;
    auto diag=[&](double a,double b){return m*(a*a+b*b)/12.;};
    body.inertia={diag(size.y,size.z),diag(size.x,size.z),diag(size.x,size.y)};
    if(!valid(body.inertia)||!valid(body.centre))throw std::invalid_argument("assembly scale");
    for(auto p:points)if(!valid(p))throw std::invalid_argument("assembly point");
    // Sample the support function along a subdivided cube. Stable tie
    // breaking keeps matching input geometry deterministic on replay.
    for(int i=-3;i<=3;++i)for(int j=-3;j<=3;++j)for(int k=-3;k<=3;++k){
        if(std::max({std::abs(i),std::abs(j),std::abs(k)})!=3)continue;
        V dir{double(i),double(j),double(k)};
        V best=points.front();double high=dot(best,dir);
        for(auto p:points)if(auto val=dot(p,dir);val>high){best=p;high=val;}
        const auto q=best-body.centre;
        if(std::find(body.support.begin(),body.support.end(),q)==body.support.end())body.support.push_back(q);
    }
    return body;
}
FreeAssembly::V FreeAssembly::omega(const Motion& state)const{
    const auto local=state.frame.local(state.angularMomentum);
    return state.frame.rotate({local.x/inertia.x,local.y/inertia.y,local.z/inertia.z});
}
void FreeAssembly::spin(Motion& state,V w)const{
    auto local=state.frame.local(w);
    state.angularMomentum=state.frame.rotate({local.x*inertia.x,local.y*inertia.y,local.z*inertia.z});
    state.quiet=0;
}
void FreeAssembly::impulse(Motion& state,V j,V r)const{
    state.velocity=state.velocity+j*(1./mass);
    state.angularMomentum=state.angularMomentum+cross(r,j);
    state.quiet=0;
}
double FreeAssembly::clearance(V p,const Floor& s){
    double level=s.floor+s.slopeX*p.x+s.slopeZ*p.z;
    if(deck(p,s))level=std::max(level,s.deckCentre.y+s.deckHalf.y);
    return p.y-level;
}
FreeAssembly::Report FreeAssembly::step(Motion& state,const Floor& s,const Material& mat,double dt)const{
    if(!(dt>0.&&dt<=1./60.)||!(mass>0.)||support.empty()||!(mat.restitution>=0.&&mat.restitution<=1.)||
       !(mat.friction>=0.&&mat.airDrag>=0.&&mat.angularDrag>=0.&&mat.gravity>=0.)||
       !std::isfinite(mat.friction+mat.airDrag+mat.angularDrag+mat.gravity)||
       !valid({s.floor,s.slopeX,s.slopeZ})||!valid(s.deckCentre)||!valid(s.deckHalf)||
       !valid(state.position)||!valid(state.velocity)||!valid(state.angularMomentum))
        throw std::invalid_argument("assembly step");
    Report report;
    if(state.sleeping())return report;
    const auto still=state.quiet;
    const V acceleration{0.,-mat.gravity,0.};
    state.position=state.position+state.velocity*dt+acceleration*(.5*dt*dt);
    state.velocity=(state.velocity+acceleration*dt)*std::exp(-dt*mat.airDrag);
    auto& frame=state.frame;
    auto turn=[](Frame f,V w,double h){
        double length=norm(w);
        if(length<1.e-12)return f;
        V axis=w*(1./length);
        double a=h*length,c=std::cos(a),sn=std::sin(a);
        auto rotate=[&](V v){return v*c+cross(axis,v)*sn+axis*(dot(axis,v)*(1.-c));};
        auto x=normalized(rotate(f.x)),z=normalized(cross(x,rotate(f.y)));
        return Frame{x,cross(z,x),z};
    };
    auto mid=state;
    mid.frame=turn(frame,omega(state),.5*dt);
    frame=turn(frame,omega(mid),dt);
    state.angularMomentum=state.angularMomentum*std::exp(-dt*mat.angularDrag);
    const V up=normalized({-s.slopeX,1.,-s.slopeZ});
    // Sequential impulses at transformed support points. Repeat contacts
    // with zero bounce to share the load between multiple resting feet.
    for(int pass=0;pass<6;++pass){
        bool touched=false;
        for(auto q:support){
            V r=frame.rotate(q),p=state.position+r;
            auto gap=clearance(p,s);
            if(gap>.0003)continue;
            const V n=deck(p,s)&&s.deckCentre.y+s.deckHalf.y>s.floor+s.slopeX*p.x+s.slopeZ*p.z?V{0,1,0}:up;
            if(!pass){++report.contacts;report.correction=std::max(report.correction,-gap);}
            auto speed=[&](){return state.velocity+cross(omega(state),r);};
            const double vn=dot(speed(),n);
            if(vn>=-1.e-8)continue;
            touched=true;
            auto effective=[&](V dir){
                V u=frame.local(cross(r,dir));
                return 1./mass+u.x*u.x/inertia.x+u.y*u.y/inertia.y+u.z*u.z/inertia.z;
            };
            const double j=-vn*(1.+(!pass&&vn<-.65?mat.restitution:0.))/effective(n);
            impulse(state,n*j,r);report.normalImpulse+=j;
            const auto v=speed(),t=v-n*dot(v,n);
            if(double speedT=norm(t);speedT>1.e-8){
                V tangent=t*(1./speedT);
                impulse(state,tangent*(-std::min(j*mat.friction,speedT/effective(tangent))),r);
            }
        }
        if(!touched)break;
    }
    state.position.y+=report.correction;
    if(report.contacts){
        state.angularMomentum=state.angularMomentum*std::exp(-dt*1.65);
        if(norm(state.velocity)<.055&&norm(omega(state))<.043){
            state.quiet=still+1;
            if(state.sleeping()){state.velocity={};state.angularMomentum={};}
            return report;
        }
    }
    state.quiet=0;
    return report;
}
}
