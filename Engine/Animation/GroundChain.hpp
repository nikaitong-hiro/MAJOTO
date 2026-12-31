#pragma once
#include "Core/Math.hpp"
#include <algorithm>
#include <cmath>

namespace ge::animation {
// A settled two-link chain. Local SI coordinates. The fixed root and joint
// centres come from the sampled rig. Heights are signed distances from the
// support plane and tangents express the artist's preferred resting directions.
struct ChainRest {
    math::Vec3 normal;
    double rootHeight;
    math::Vec3 firstTangent,secondTangent;
    double jointHeight,tipHeight;
};
struct SupportedChain {
    math::Vec3 joint,tip;
    bool limited{};
};
[[nodiscard]] inline std::optional<SupportedChain> support_chain(
    math::Vec3 root,math::Vec3 joint,math::Vec3 tip,const ChainRest& pose){
    using math::Vec3;
    using math::dot;
    auto normal=math::unit(pose.normal);
    if(!normal || !std::isfinite(pose.rootHeight) || pose.rootHeight<0. ||
       !std::isfinite(pose.jointHeight) || pose.jointHeight<0. ||
       !std::isfinite(pose.tipHeight) || pose.tipHeight<0.)return {};
    bool limited=false;
    double height=pose.rootHeight;
    auto segment=[&](Vec3 link,Vec3 tangent,double target)->std::optional<Vec3>{
        double length=math::length(link);
        if(!std::isfinite(length)||length<1.e-7)return {};
        auto dir=math::unit(tangent-*normal*dot(*normal,tangent));
        if(!dir)return {};
        // Select a point on the intersection of the link's sphere and
        // target plane. An unreachable plane must never stretch the limb.
        double drop=std::clamp(target-height,-length,length);
        limited|=std::abs(height+drop-target)>1.e-8;
        height+=drop;
        double run=std::sqrt(std::max(0.,(length-drop)*(length+drop)));
        return *dir*run+*normal*drop;
    };
    auto upper=segment(joint-root,pose.firstTangent,pose.jointHeight);
    if(!upper)return {};
    auto lower=segment(tip-joint,pose.secondTangent,pose.tipHeight);
    if(!lower)return {};
    return SupportedChain{root+*upper,root+*upper+*lower,limited};
}
}
