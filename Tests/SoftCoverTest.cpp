#include "Renderer/SoftCover.hpp"
#include <iostream>
using ge::render::SoftCover;
using ge::math::Vec3;
int main(){
    const Vec3 up{0,1,0};
    SoftCover blocker({0,.12,0},.065);
    double last=blocker.sample({},up);
    if(last!=1.||blocker.sample({},up*-1)!=0.||blocker.sample({0,.12,0},up)!=0.)return 1;
    for(int i=1;i<=200;++i){
        const double n=blocker.sample({i*.001,0,0},up);
        if(!(n>=0.&&n<=last&&last-n<.03))return 2;
        last=n;
    }
    if(last!=0.||blocker.sample({0,-1.,0},up)>.1||SoftCover({},0).sample({},up)!=0.)return 3;
    const double a=blocker.sample({.07,0,0},up);
    if(!(a>.1&&a<.9)||a!=blocker.sample({-.07,0,0},up))return 4;
    std::cout<<"PASS soft cover edge="<<a<<" samples=200, mirrored and behind checked\n";
}
