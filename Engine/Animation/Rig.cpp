#include "Animation/Rig.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <numbers>

namespace ge::animation {
Local blend(const Local& a,const Local& b,double t){
    return {a.offset*(1-t)+b.offset*t,Quaternion::slerp(a.rotation,b.rotation,t)};
}
std::vector<Local> Clip::sample(std::span<const Joint> rig,double time) const{
    if(!(duration>0 && std::isfinite(duration) && std::isfinite(time)) || tracks.size()!=rig.size())
        throw std::invalid_argument("invalid animation clip");
    double t=std::fmod(time,duration);
    if(t<0) t+=duration;
    std::vector<Local> out;out.reserve(rig.size());
    for(size_t i=0;i<rig.size();++i){
        const auto& track=tracks[i];
        double last=-1;
        for(const Key& k:track){
            if(!(k.time>=0 && k.time>last && k.time<=duration)) throw std::invalid_argument("invalid keyframe time");
            last=k.time;
        }
        if(track.empty()){out.push_back(rig[i].rest);continue;}
        auto next=std::ranges::upper_bound(track,t,{},&Key::time);
        if(next==track.begin()){out.push_back(next->local);continue;}
        if(next==track.end()){out.push_back(track.back().local);continue;}
        auto& prev=*(next-1);
        out.push_back(blend(prev.local,next->local,(t-prev.time)/(next->time-prev.time)));
    }
    return out;
}
Rig::Rig(std::vector<Joint> joints):joints_(std::move(joints)){
    if(joints_.empty()) throw std::invalid_argument("empty skeleton");
    std::vector<Local> rest;
    std::unordered_set<std::string> names;
    for(auto& joint:joints_){
        if(joint.name.empty() || !names.insert(joint.name).second || joint.parent>=int(rest.size()) ||
           joint.parent<-1 || ((joint.parent<0)!=rest.empty())) throw std::invalid_argument("invalid joint hierarchy");
        rest.push_back(joint.rest);
    }
    for(auto& m:globals(rest)) inverse_bind_.push_back(m.inverse().value());
}
std::vector<Mat4> Rig::globals(std::span<const Local> local) const{
    if(local.size()!=joints_.size()) throw std::invalid_argument("pose size");
    std::vector<Mat4> out;out.reserve(local.size());
    for(size_t i=0;i<local.size();++i){
        auto m=Mat4::translation(local[i].offset)*Mat4::rotation(local[i].rotation);
        auto p=joints_[i].parent;
        out.push_back(p<0?m:out[p]*m);
    }
    return out;
}
std::vector<Mat4> Rig::palette(std::span<const Local> local) const{
    auto world=globals(local);
    for(size_t i=0;i<world.size();++i) world[i]=world[i]*inverse_bind_[i];
    return world;
}
Deformed Rig::skin(std::span<const Mat4> palette,Vec3 p,Vec3 n,const Skin& skin){
    Vec3 pos{},normal{};
    double sum=0;
    for(int k=0;k<4;++k){
        auto weight=skin.weights[k];
        if(weight==0) continue;
        auto index=skin.joints[k];
        if(index>=palette.size() || !(weight>0 && weight<=1)) throw std::invalid_argument("invalid skin influence");
        auto& m=palette[index];
        auto v=[&](int r){return m.m[r][0]*n.x+m.m[r][1]*n.y+m.m[r][2]*n.z;};
        pos=pos+m.point(p).value()*weight;
        normal=normal+Vec3{v(0),v(1),v(2)}*weight;
        sum+=weight;
    }
    if(std::abs(sum-1)>1e-7) throw std::invalid_argument("unnormalized skin");
    return {pos,unit(normal).value_or(n)};
}
const Rig& Walker::rig(){
    static const Rig body({
        {"Pelvis",-1,{{0,.98,0}}},{"Chest",pelvis,{{0,.33,0}}},{"Head",chest,{{0,.30,0}}},
        {"Thigh.L",pelvis,{{0,0,-.101}}},{"Shin.L",thighL,{{0,-.44,0}}},{"Foot.L",shinL,{{0,-.44,0}}},
        {"Thigh.R",pelvis,{{0,0,.101}}},{"Shin.R",thighR,{{0,-.44,0}}},{"Foot.R",shinR,{{0,-.44,0}}},
        {"Arm.L",chest,{{0,.13,-.221}}},{"Elbow.L",armL,{{0,-.31,0}}},{"Hand.L",elbowL,{{0,-.26,0}}},
        {"Arm.R",chest,{{0,.13,.221}}},{"Elbow.R",armR,{{0,-.31,0}}},{"Hand.R",elbowR,{{0,-.26,0}}}
    });
    return body;
}
Capsule Walker::collider() const{return {root+Vec3{0,.27,0},root+Vec3{0,1.55,0},.27};}
Mat4 Walker::model() const{return Mat4::translation(root)*Mat4::rotation(Quaternion::axis_angle({0,1,0},yaw));}
std::vector<Local> Walker::pose() const{
    if(!std::isfinite(distance) || !(weight>=0 && weight<=1)) throw std::invalid_argument("invalid walker control");
    auto z=[](double angle){return Quaternion::axis_angle({0,0,1},angle);};
    const auto& skeleton=rig().joints();
    static const Clip gait=[&]{
        Clip clip;
        clip.tracks.resize(count);
        for(int i=0;i<=8;++i){
            double t=i/8.,a=std::cos(2*std::numbers::pi*t);
            auto key=[&](Bone bone,Quaternion q){clip.tracks[bone].push_back({t,{skeleton[bone].rest.offset,q}});};
            key(chest,Quaternion::axis_angle({0,1,0},a*.115));
            key(head,Quaternion::axis_angle({0,1,0},-a*.09));
            key(armL,z(-a*.49-.13));key(armR,z(a*.49-.13));
            key(elbowL,z(.35+.11*a));key(elbowR,z(.35-.11*a));
        }
        return clip;
    }();
    double t=distance/cycle;t-=std::floor(t);
    auto local=gait.sample(skeleton,t);
    for(size_t i=0;i<local.size();++i) local[i]=blend(skeleton[i].rest,local[i],weight);
    // Stance moves backwards by exactly the controller's displacement. During swing
    // solve the two-link chain for the lifted ankle, then level the boot.
    double height=.955-weight*(.065+.016*std::cos(4*std::numbers::pi*t));
    local[pelvis].offset.y=height;
    for(int i=0;i<2;++i){
        double phase=std::fmod(t+.5*i,1.);
        double swing=std::max(0.,phase*2-1);
        double x=phase<=.5?.32-phase*cycle:-.32+.64*swing*swing*(3-2*swing);
        double ankle=.10+.128*weight*std::sin(swing*std::numbers::pi);
        x*=weight;
        double dy=height-ankle;
        double a=std::atan2(x,dy),b=std::acos(std::clamp(std::hypot(x,dy)/.88,0.,1.));
        unsigned base=i?thighR:thighL;
        local[base].rotation=z(a+b);
        local[base+1].rotation=z(-2*b);
        local[base+2].rotation=z(b-a);
    }
    return local;
}
}
