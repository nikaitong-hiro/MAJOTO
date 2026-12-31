#include "World/GuidedPath.hpp"
#include <limits>
#include <iostream>
using ge::math::Vec3;
using ge::world::GuidedPath;
void check(bool pass){if(!pass)throw std::runtime_error("Path test failed");}
int main(){
    const Vec3 p[]={{},{0,0,-2},{0,-4,-2},{0,-8,-2},{3,-8,-2}};
    GuidedPath path(p);
    check(path.length()==13.&&path.position(-1.)==p[0]&&path.position(14.)==p[4]);
    check(path.position(4.)==Vec3{0,-2,-2}&&path.position(12.)==Vec3{2,-8,-2});
    const auto mid=path.sample(6.);
    check(std::abs(mid.yaw-std::numbers::pi*.25)<1.e-10&&mid.pitch< -1.56);
    int count=0;
    for(bool reverse:{false,true}){
        count=0;
        check(path.clear(reverse?13.:0.,reverse?0.:13.,[&](Vec3 a,Vec3 b){
            int start=reverse?4-count:count;++count;
            return a==p[start]&&b==p[reverse?start-1:start+1];}));
        check(count==4&&!path.clear(reverse?10.:2.,reverse?2.:10.,[](Vec3,Vec3 b){return b.y!=-4.;}));
    }
    Vec3 shaft[]={{0,0,0},{0,3,0}};
    check(GuidedPath(shaft,1.7).sample(0).yaw==1.7);
    Vec3 seam[]={{},{.02,0,1},{0.,0,2}};
    GuidedPath join(seam);
    for(int i=0;i<200;++i)check(std::abs(join.sample(i*.01).yaw)>3.1);
    for(double bad:{0.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){
        bool invalid=false;
        try{shaft[1].y=bad;GuidedPath test(shaft);(void)test;}catch(const std::invalid_argument&){invalid=true;}
        check(invalid);
    }
    std::cout<<"PASS distance, endpoints, vertical heading, seam, both sweeps, invalid vertices\n";
}
