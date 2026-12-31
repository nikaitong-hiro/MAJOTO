#include "Animation/GroundChain.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>

int main(){
    using namespace ge::math;
    using namespace ge::animation;
    const auto require=[](bool good){if(!good)throw std::runtime_error("ground chain");};
    Vec3 root{.1,1.2,.03},joint{.2,.9,.05},tip{.2,.69,-.03};
    int cases=0;
    for(double sign:{-1.,1.})for(int i=-20;i<=20;++i)for(int j=0;j<=80;++j){
        Vec3 n=*unit(Vec3{.17,i*.025,sign});
        ChainRest p{n,.14,{.3,-1.,.02},{.67,-.83,.05},.042+j*.002,.04};
        auto result=support_chain(root,joint,tip,p);
        require(result&&!result->limited);
        require(std::abs(length(result->joint-root)-length(joint-root))<1.e-12);
        require(std::abs(length(result->tip-result->joint)-length(tip-joint))<1.e-12);
        require(std::abs(dot(result->joint-root,n)+p.rootHeight-p.jointHeight)<1.e-12);
        require(std::abs(dot(result->tip-root,n)+p.rootHeight-p.tipHeight)<1.e-12);
        ++cases;
    }
    ChainRest p{{0,0,1},1.5,{1,0,0},{0,1,0},0.,0.};
    auto r=support_chain(root,joint,tip,p);
    require(r&&r->limited&&std::abs(length(r->tip-root)-length(joint-root)-length(tip-joint))<1.e-12);
    require(!support_chain(root,root,tip,p));
    p.firstTangent=p.normal;
    require(!support_chain(root,joint,tip,p));
    p.firstTangent={1,0,0};p.rootHeight=std::numeric_limits<double>::quiet_NaN();
    require(!support_chain(root,joint,tip,p));
    std::cout<<cases<<" reachable joint pairs and limit cases passed\n";
}
