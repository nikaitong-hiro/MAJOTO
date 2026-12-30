#include "Animation/LocalPose.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace ge::math;
using ge::animation::LocalPose;
namespace {
void check(bool ok){if(!ok)throw std::runtime_error("LocalPose invariant failed");}
void near(Vec3 a,Vec3 b,double eps=1e-9){check(length(a-b)<eps);}
void reject(Vec3 centre,Vec3 x,Vec3 y,Vec3 radius,Vec3 delta){
    try{LocalPose bad(centre,x,y,radius,delta);}
    catch(const std::invalid_argument&){return;}
    throw std::runtime_error("invalid brush accepted");
}
}
int main(){
    const Vec3 c{.4,1.5,-.35},x{1,0,0},y{0,1,0},z{0,0,1},radius{.08,.09,.12},delta{.039,.008,-.012};
    const LocalPose brush(c,x,y,radius,delta),disabled(c,x,y,radius,{});
    Vec3 p=c,n=y;
    check(!disabled.apply(p,n)&&p==c&&n==y);
    check(brush.apply(p,n));near(p,c+delta);near(n,y);
    p=c+z*.14;auto original=p;
    check(!brush.apply(p,n)&&p==original&&n==y);
    p=c;Vec3 invalid{};check(!brush.apply(p,invalid)&&p==c);
    auto nan=std::numeric_limits<double>::quiet_NaN();
    reject({nan,0,0},x,y,radius,delta);reject(c,{},y,radius,delta);
    reject(c,x,x,radius,delta);reject(c,x,y,{1,0,1},delta);
    reject(c,x,y,radius,{1,0,0});reject(c,x,y,radius,{0,nan,0});
    const auto f=[&](Vec3 q){auto normal=z;(void)brush.apply(q,normal);return q;};
    const auto rotate=[](Vec3 q){return Vec3{-q.z,q.x,-q.y};};
    const LocalPose rotated(rotate(c),rotate(x),rotate(y),radius,rotate(delta));
    double minDet=1.,maxError=0.;int count=0;
    for(int i=-11;i<=11;i++)for(int j=-11;j<=11;j++)for(int k=-11;k<=11;k++){
        Vec3 a=c+Vec3{.008*i,.009*j,.012*k},b=rotate(a),bn=rotate(z);
        Vec3 q=a,qn=z;
        const bool active=brush.apply(q,qn);
        (void)rotated.apply(b,bn);near(b,rotate(q));near(bn,rotate(qn));
        check(length(q-a)<=length(delta)+1e-10);near(q,f(a));
        if(!active)continue;
        ++count;
        const auto tangent=[&](Vec3 v){constexpr double h=1e-7;return (f(a+v*h)-f(a-v*h))*(.5/h);};
        const Vec3 dx=tangent(x),dy=tangent(y),dz=tangent(z);
        minDet=std::min(minDet,dot(cross(dx,dy),dz));
        maxError=std::max(maxError,length(qn-unit(cross(dx,dy)).value()));
    }
    check(count>4000&&minDet>.15&&maxError<2e-6);
    std::cout<<"PASS LocalPose samples="<<count<<" minDet="<<minDet<<" maxNormalError="<<maxError<<"\n";
}
