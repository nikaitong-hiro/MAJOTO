#include "Physics/FlightAim.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace {
using namespace ge::physics;
using ge::math::Vec3;
constexpr double frame=1./120.,rad=std::numbers::pi_v<double>/180.;

void check(bool ok,const char* reason){
    if(!ok) throw std::runtime_error(reason);
}

double angle(double from,double to){return std::remainder(to-from,360.);}
bool near(double a,double b,double tolerance=1.e-9){return std::abs(a-b)<=tolerance;}

struct Eye {
    Vec3 right,up,front;
};

Eye eye(double heading,double pitch,double bank){
    const double h=heading*rad,p=pitch*rad,b=bank*rad;
    const Vec3 right{std::cos(h),0.,std::sin(h)};
    const Vec3 up{-std::sin(h)*std::sin(p),std::cos(p),std::cos(h)*std::sin(p)};
    return {right*std::cos(b)-up*std::sin(b),up*std::cos(b)+right*std::sin(b),
            {std::sin(h)*std::cos(p),std::sin(p),-std::cos(h)*std::cos(p)}};
}

bool move(FlightAim& aim,const FixedWing& flight,Eye camera,double fov,double dx,double dy,int rate=100,bool invert=false){
    return aim.move(flight,camera.right,camera.up,camera.front,fov,dx,dy,rate,invert);
}

void mouse(){
    FixedWing plane;
    plane.reset(0,{0.,1300.,0.},355.,145.);
    FlightAim target;
    target.align(plane);
    const auto original=eye(plane.heading,plane.pitch,0.);
    check(near(ge::math::dot(target.direction(),original.front),1.),"Align does not point along the actual nose");
    check(move(target,plane,original,60.,45.,-20.),"Pointer motion rejected");
    check(target.heading>5. && target.heading<15. && target.pitch>5.,"Right/up motion did not cross north");
    const auto heading=target.heading,pitch=target.pitch;
    check(!move(target,plane,eye(170.,-45.,35.),65.,0.,0.) && target.heading==heading && target.pitch==pitch,
          "Changing view without accepted pointer motion moved the world target");

    auto edge=target;
    check(move(edge,plane,eye(150.,-12.,32.),55.,9.,-5.) &&
          std::abs(angle(target.heading,edge.heading))<9. && std::abs(target.pitch-edge.pitch)<9.,
          "Moving an off-screen target snapped to the camera");
    check(!edge.move(plane,{0.,0.,0.},{0.,1.,0.},{0.,0.,-1.},60.,10.,0.,100,false),
          "Invalid camera basis accepted");
    check(!move(edge,plane,original,60.,std::numeric_limits<double>::infinity(),0.),
          "Non-finite pointer accepted");

    FlightAim perspective;
    perspective.align(plane);
    const double gain=.01*std::tan(60.*rad*.5);
    const auto coords=[&](const FlightAim& aim){
        const auto ray=aim.direction();
        const auto depth=ge::math::dot(original.front,ray);
        return std::array{ge::math::dot(original.right,ray)/depth,ge::math::dot(original.up,ray)/depth};
    };
    check(move(perspective,plane,original,60.,33.,-11.),"First perspective shift ignored");
    const auto first=coords(perspective);
    check(move(perspective,plane,original,60.,-7.,4.),"Second perspective shift ignored");
    const auto second=coords(perspective);
    check(near(first[0],33.*gain) && near(first[1],11.*gain) &&
          near(second[0],26.*gain) && near(second[1],7.*gain),"Projection did not move additive screen-plane pixels");

    FlightAim rolled,flipped,zoomed,sensitive;
    rolled.align(plane);flipped.align(plane);zoomed.align(plane);sensitive.align(plane);
    const auto tilted=eye(plane.heading,plane.pitch,45.);
    check(move(rolled,plane,tilted,60.,34.,0.) && rolled.pitch<plane.pitch-5.,
          "Screen-right motion did not follow the actual rolled camera");
    check(move(flipped,plane,original,60.,0.,-18.,100,true) && flipped.pitch<plane.pitch,
          "Vertical inversion failed");
    check(move(zoomed,plane,original,35.,33.,0.) && move(sensitive,plane,original,35.,33.,0.,200) &&
          std::abs(angle(plane.heading,zoomed.heading))<std::abs(angle(plane.heading,sensitive.heading)) &&
          std::abs(angle(plane.heading,zoomed.heading))<std::abs(angle(plane.heading,heading)),
          "FOV or sensitivity did not scale optical travel");
}

void follow(int type,bool left){
    FixedWing plane;
    plane.reset(type,{0.,1800.,0.},left?5.:355.,145.);
    FlightAim aim;
    aim.align(plane);
    check(move(aim,plane,eye(plane.heading,plane.pitch,0.),55.,left?-52.:52.,left?12.:-12.),
          "Follow target was not initialized");
    const auto wantedHeading=aim.heading,wantedPitch=aim.pitch;
    double maxBank=0.,overshoot=0.;
    for(int i=0;i<24*120;++i){
        plane.step(aim.follow(plane,{},frame),frame,0.,false);
        maxBank=std::max(maxBank,std::abs(plane.bank));
        overshoot=std::max(overshoot,angle(wantedHeading,plane.heading)*(left?-1.:1.));
    }
    std::cout<<(type?"Trident":"A320")<<(left?" left":" right")<<" heading error "<<angle(wantedHeading,plane.heading)
             <<" deg pitch error "<<wantedPitch-plane.pitch<<" deg bank "<<plane.bank<<" peak "<<maxBank
             <<" overshoot "<<overshoot<<'\n';
    check(!plane.failed && aim.heading==wantedHeading && aim.pitch==wantedPitch &&
          std::abs(angle(wantedHeading,plane.heading))<.25 &&
          std::abs(wantedPitch-plane.pitch)<.12 && std::abs(plane.bank)<1. && maxBank>19. && overshoot<1.,
          "Hands-off mouse follow did not converge or roll out");
}

void persistence(int type){
    FixedWing plane;
    plane.reset(type,{0.,1500.,0.},355.,145.);
    FlightAim aim;
    aim.align(plane);
    check(move(aim,plane,eye(plane.heading,plane.pitch,25.),55.,46.,-22.),"Initial persistence target ignored");
    for(int i=0;i<133;++i)
        plane.step(aim.follow(plane,{.12,0.,0.,false},frame),frame,0.,false);
    // Save during keyboard ownership with a fresh mouse event still pending.
    plane.step(aim.follow(plane,{0.,-.3,-1.,false},frame),frame,0.,false);
    check(move(aim,plane,eye(plane.heading,plane.pitch,plane.bank),55.,15.,-8.),"Pending event ignored");
    const auto savedAim=aim.encode();
    FlightAim restored;
    restored.decode(savedAim);
    FixedWing restoredPlane;
    restoredPlane.decode(plane.encode());
    check(restored.encode()==savedAim && savedAim.find('\n')==savedAim.npos,"Invalid aim snapshot shape");
    for(int i=0;i<960;++i){
        const FlightInput keys{0.,i>=120 && i<185?.4:0.,i>=280 && i<380?-1.:0.,false};
        const auto a=aim.follow(plane,keys,frame),b=restored.follow(restoredPlane,keys,frame);
        check(a.power==b.power && a.pitch==b.pitch && a.roll==b.roll && a.brake==b.brake,"Resumed aim emitted different input");
        plane.step(a,frame,0.,false);
        restoredPlane.step(b,frame,0.,false);
        check(plane.encode()==restoredPlane.encode() && aim.encode()==restored.encode(),"Resumed aim diverged during replay");
    }
    const auto current=restored.encode();
    for(const auto& bad:{std::string{},savedAim+" ",savedAim+"\n",savedAim+" 0",
                         std::string("FA2")+savedAim.substr(3),std::string("FA1 nan")+savedAim.substr(savedAim.find(' ',4))}){
        bool rejected=false;
        try{restored.decode(bad);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected && restored.encode()==current,"Invalid aim snapshot altered existing aim state");
    }
}

void override_and_rotation(int type){
    FixedWing plane;
    plane.reset(type,{0.,1500.,0.},3.,145.);
    FlightAim aim;
    aim.align(plane);
    const auto original=eye(plane.heading,plane.pitch,0.);
    check(move(aim,plane,original,60.,42.,-12.),"Could not create mouse target before takeover");
    const double fixedPitch=aim.pitch;
    const auto commands=aim.follow(plane,{.4,0.,-1.,true},frame);
    check(commands.roll==-1. && commands.power==.4 && commands.brake && aim.heading==plane.heading &&
          aim.pitch==fixedPitch && commands.pitch>0.,"Lateral keys did not independently override or keep throttle and brake");
    for(int i=0;i<180;++i)plane.step(aim.follow(plane,{0.,0.,-1.,false},frame),frame,0.,false);
    const double released=plane.heading;
    for(int i=0;i<360;++i)plane.step(aim.follow(plane,{},frame),frame,0.,false);
    std::cout<<"release "<<released<<" final "<<plane.heading<<" target "<<aim.heading
             <<" bank "<<plane.bank<<" yaw "<<plane.yaw_rate()<<" slip "<<plane.sideslip()<<'\n';
    check(angle(released,plane.heading)<.1 && std::abs(angle(plane.heading,aim.heading))<.3,
          "Releasing lateral key pulled nose back to discarded mouse target");
    check(move(aim,plane,eye(plane.heading,plane.pitch,0.),60.,32.,8.),"Could not restore mouse target");
    const double fixedHeading=aim.heading;
    for(int i=0;i<180;++i)plane.step(aim.follow(plane,{0.,-.55,0.,false},frame),frame,0.,false);
    const double releasedPitch=plane.pitch;
    for(int i=0;i<240;++i)plane.step(aim.follow(plane,{},frame),frame,0.,false);
    check(aim.heading==fixedHeading && near(aim.pitch,releasedPitch) && near(plane.pitch,releasedPitch,.2),
          "Pitch key failed to release at actual nose pitch");

    plane.reset(type,{0.,0.,1470.});
    aim.align(plane);
    check(move(aim,plane,eye(0.,0.,0.),60.,43.,-25.),"Ground target setup failed");
    for(int i=0;i<480;++i)plane.step(aim.follow(plane,{},frame),frame,0.,true);
    check(plane.heading==0. && plane.pitch==0. && plane.position==Vec3{0.,0.,1470.} && plane.grounded,
          "Stationary target caused rotation or vertical movement");
    aim.align(plane);
    check(move(aim,plane,eye(0.,0.,0.),60.,0.,-2.5),"Subtle runway target setup failed");
    int i=0;
    for(;i<50*120 && plane.grounded;++i){
        const auto onStrip=std::abs(plane.position.z)<1600.;
        plane.step(aim.follow(plane,{i<440?1.:0.,0.,0.,false},frame),frame,0.,onStrip);
    }
    check(!plane.grounded && !plane.failed,"Near-level mouse target blocked automatic rotation");
    std::cout<<(type?"Trident":"A320")<<" automatic takeoff with active target after "<<i*frame<<" s\n";
}
}

int main() try{
    mouse();
    for(int type=0;type<2;++type){
        follow(type,false);
        follow(type,true);
        override_and_rotation(type);
        persistence(type);
    }
    std::cout<<"FlightAim PASS / perspective / roll and invert / FOV and sensitivity / both turn directions across north / steady nose pitch / per-axis takeover / frozen view / static ground and automatic rotation / deterministic resume\n";
    return 0;
}catch(const std::exception& e){
    std::cerr<<e.what()<<'\n';
    return 1;
}
