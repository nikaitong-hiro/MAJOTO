#pragma once
#include "Core/Math.hpp"
#include <vector>
#include <string>
namespace ge::animation {
using namespace math;
struct Local {
    Vec3 offset{};
    Quaternion rotation=Quaternion::axis_angle({0,1,0},0);
};
struct Joint {
    std::string name;
    int parent;
    Local rest;
};
struct Key {
    double time{};
    Local local;
};
using Track=std::vector<Key>;
struct Clip {
    double duration=1;
    std::vector<Track> tracks;
    std::vector<Local> sample(std::span<const Joint> rig,double time) const;
};
Local blend(const Local& a,const Local& b,double t);
struct Skin {
    std::array<unsigned,4> joints{};
    std::array<double,4> weights{1,0,0,0};
};
struct Deformed {Vec3 position,normal;};
class Rig {
    std::vector<Joint> joints_;
    std::vector<Mat4> inverse_bind_;
public:
    explicit Rig(std::vector<Joint> joints);
    const auto& joints() const{return joints_;}
    std::vector<Mat4> globals(std::span<const Local> local) const;
    std::vector<Mat4> palette(std::span<const Local> local) const;
    static Deformed skin(std::span<const Mat4> palette,Vec3 position,Vec3 normal,const Skin& weights);
};
enum Bone:unsigned {pelvis,chest,head,thighL,shinL,footL,thighR,shinR,footR,armL,elbowL,handL,armR,elbowR,handR,count};
struct Capsule {
    Vec3 lower,upper;
    double radius{};
};
struct Walker {
    static constexpr double cycle=1.28;
    Vec3 root{};
    double yaw{},distance{},weight{};
    Capsule collider() const;
    Mat4 model() const;
    std::vector<Local> pose() const;
    static const Rig& rig();
};
}
