#include "Physics/FixedWing.hpp"
#include "Physics/AircraftMotion.hpp"
#include "Physics/MeasuredWings.hpp"
#include <cmath>
#include <iostream>
#include <numbers>
#include <limits>
#include <stdexcept>

namespace {
using ge::physics::FixedWing;
static_assert(ge::physics::su27Leading(0.,5.)==0.);
static_assert(ge::physics::su27Leading(0.,10.5)==.315);
static_assert(ge::physics::su27Leading(0.,18.)==.63);
static_assert(ge::physics::su27Leading(.9,16.)==.9);
using ge::physics::FlightInput;
constexpr double step=1./120.;

void check(bool ok,const char* reason){
    if(!ok) throw std::runtime_error(reason);
}

void run(FixedWing& plane,int frames,FlightInput input={},bool runway=true,double ground=0.){
    for(int i=0;i<frames;++i) plane.step(input,step,ground,runway);
}

bool on_runway(const FixedWing& plane){
    return std::abs(plane.position.x)<=33. && std::abs(plane.position.z)<=1600.;
}

void potable_loading(){
    using namespace ge::physics;
    auto wet=airframe(0).standard;
    FixedWing a,b;
    a.reset(0,{});
    const auto empty=a.mass();
    check(a.encode().starts_with("FW8 "),"unchanged dry format");
    wet.potableMg=potableLimitMg;
    b.reset(0,{},0.,0.,wet);
    const auto loaded=b.mass();
    check(loaded.kg==empty.kg+200.&&loaded.fuel()==empty.fuel()&&
        std::abs(loaded.cg+1600./66200.)<1.e-12&&loaded.ixx>empty.ixx&&loaded.iyy>empty.iyy&&loaded.izz>empty.izz,
        "potable load moment or duplicated weight");
    check(b.rotation_speed()>a.rotation_speed()&&b.encode().starts_with("FW9 "),"water rotation speed");
    for(int i=1;i<aircraftCount;++i){
        auto other=airframe(i).standard;other.potableMg=1;
        check(!valid_load(i,other),"unsupported water station");
    }
    auto over=wet;over.potableMg++;check(!valid_load(0,over),"water capacity");
    over.potableMg=-1;check(!valid_load(0,over),"negative water");
    auto limit=airframe(0).standard;
    limit.front=limit.rear=90;limit.frontHold=limit.rearHold=3400.;limit.wings=9000.;
    check(valid_load(0,limit),"dispatch at mass limit");
    limit.potableMg=1;check(!valid_load(0,limit),"water exceeded gross mass");
    const auto dryVr=a.rotation_speed(),wetVr=b.rotation_speed();
    for(auto* f:{&a,&b}){
        for(int i=0;i<7200&&f->grounded;++i)f->step({1.},step,0.,true);
        check(!f->failed&&!f->grounded,"water takeoff");
    }
    check(b.position.z<a.position.z&&std::abs(b.mass().kg+b.fuel_used()-loaded.kg)<1.e-8,
        "water charge or takeoff ordering");
    std::cout.precision(13);
    std::cout<<"POTABLE dry_kg="<<empty.kg<<" full_kg="<<loaded.kg<<" full_cg_m="<<loaded.cg
             <<" dry_Vr="<<dryVr<<" full_Vr="<<wetVr<<" dry_run_m="<<-a.position.z<<" full_run_m="<<-b.position.z
             <<" full_Ixx="<<loaded.ixx<<" full_Iyy="<<loaded.iyy<<" full_Izz="<<loaded.izz<<"\n";
    const auto before=b.encode();
    FixedWing clone;clone.decode(before);
    check(clone.encode()==before&&clone.dispatch().potableMg==potableLimitMg,"FW9 read");
    auto corrupt=before.substr(0,before.rfind(' '))+" 200000001";
    bool bad=false;
    try{clone.decode(corrupt);}catch(const std::exception&){bad=true;}
    check(bad&&clone.encode()==before,"reject tank overflow");
    run(clone,300,{1.},false);run(b,300,{1.},false);
    check(clone.encode()==b.encode(),"water replay");
}
void loading(int type){
    using namespace ge::physics;
    const auto& a=airframe(type);
    FixedWing jet;
    jet.reset(type,{});
    const auto ref=jet.mass();
    check(ref.kg==(type?54200.:66000.) && ref.cg==0. && ref.ixx==a.roll && ref.iyy==a.pitch &&
          ref.izz==a.yaw && jet.fuel_flow()==0.,"Dispatch datum");
    const auto depart=[&](std::string_view name){
        auto sheet=load_preset(type,name);
        jet.reset(type,{},0.,0.,sheet);
        const auto initial=jet.mass();
        for(int i=0;i<7200 && jet.grounded;++i)jet.step({1.},step,0.,true);
        check(!jet.failed && !jet.grounded && jet.fuel_used()>10. &&
              std::abs(jet.mass().kg+jet.fuel_used()-initial.kg)<1.e-8,"No liftoff or fuel loss");
        std::cout<<"LOAD "<<type<<" "<<name<<" kg="<<initial.kg<<" cg="<<initial.cg<<" Vr="<<jet.rotation_speed()
                 <<" runway_m="<<-jet.position.z<<" pitch="<<jet.pitch<<" used="<<jet.fuel_used()<<"\n";
        return -jet.position.z;
    };
    const double stdRun=depart("standard"),light=depart("light"),full=depart("full");
    const double fwd=depart("forward"),aft=depart("aft");
    check(full>stdRun+100. && stdRun>light+100. && fwd>stdRun+1. && stdRun>aft+1.,"Payload ordering");
    auto offset=a.standard;offset.front+=4;offset.rear-=4;
    jet.reset(type,{},0.,0.,offset);
    const auto moved=jet.mass();
    check(moved.kg==ref.kg && std::abs(moved.cg-720.*a.seatArm/ref.kg)<1.e-10 && moved.ixx==ref.ixx &&
          std::abs(ref.iyy-moved.iyy-ref.kg*moved.cg*moved.cg)<1.e-7,"Parallel axis");
    jet.reset(type,{0.,5400.,0.},0.,180.,load_preset(type,"transfer"));
    auto lost=jet;
    for(int i=1;i<=lost.engine_count();++i)lost.set_engine_out(i,true);
    run(lost,240);
    check(lost.fuel_used()==0. && lost.fuel_flow()==0.,"Offline still billed");
    lost=jet;lost.set_engine_out(1,true);
    check(std::abs(lost.fuel_flow()/jet.fuel_flow()-(1.-1./lost.engine_count()))<1.e-10,"Station burn ratio");
    const auto start=jet.mass();
    run(jet,60);
    check(jet.mass().centre<2. && jet.mass().centre>0. && jet.mass().wings==start.wings,"Centre feed first");
    FixedWing copy;copy.decode(jet.encode());
    run(jet,1380);run(copy,1380);
    check(jet.mass().centre==0. && jet.mass().wings<start.wings && jet.mass().ixx<start.ixx &&
          std::abs(jet.mass().wings+jet.fuel_used()-6002.)<1.e-8 && jet.encode()==copy.encode(),"Tank crossover");
    jet.reset(type,{0.,5400.,0.},0.,180.,load_preset(type,"reserve"));
    run(jet,1440,{1.});
    jet.set_engine_out(1,true);jet.set_engine_out(1,false);run(jet,120,{1.});
    check(jet.starved() && jet.mass().fuel()==0. && jet.fuel_used()==2. && jet.fuel_flow()==0. &&
          jet.propulsion().gross==0. && jet.propulsion().drag>0. && jet.engine(1).offline,"Starved restart");
    auto save=jet.encode();copy.decode(save);
    auto original=a.standard;
    for(int i=0;i<6;++i){
        auto invalid=original;
        if(!i)invalid.front=-1;
        if(i==1)invalid.wings=std::numeric_limits<double>::quiet_NaN();
        if(i==2)invalid.centre=6100.;
        if(i==3){invalid.rear=0;invalid.front=a.seatsPerZone;invalid.frontHold=a.holdLimit;invalid.rearHold=0.;}
        if(i==4){invalid=load_preset(type,"full");invalid.wings=12000.;}
        if(i==5)invalid.frontHold=a.holdLimit+1.;
        bool bad=false;
        try{copy.reset(type,{},0.,0.,invalid);}catch(const std::invalid_argument&){bad=true;}
        check(bad && copy.encode()==save,"Rejected load mutated jet");
    }
    for(int i=0;i<21;++i)save.resize(save.rfind(' '));
    for(auto suffix:{" -1 10 0 0 0 0 0 0"," 0 0 0 0 0 0 1 0"," 0 0 0 0 0 0 0 -0.41"}){
        bool bad=false;
        try{copy.decode(save+suffix);}catch(const std::invalid_argument&){bad=true;}
        check(bad && copy.encode()==jet.encode(),"Invalid load committed");
    }
}

void stationary(int type){
    FixedWing plane;
    plane.reset(type,{0.,0.,0.},-90.);
    run(plane,720,{0.,1.,1.});
    check(plane.type()==type && plane.heading==270. && plane.position==ge::math::Vec3{} &&
          plane.speed==0. && plane.vertical==0. && plane.pitch==0. && plane.grounded,
          "Stationary control input moved or rotated the aircraft");
    run(plane,720,{1.,1.,1.,true});
    check(plane.grounded && plane.position==ge::math::Vec3{} && plane.heading==270. && plane.throttle==1.,
          "Wheel brake did not hold at full power");
    run(plane,480,{0.,0.,1.});
    check(plane.grounded && plane.speed>5. && plane.heading>270. && plane.position.x<0. &&
          plane.position.y==0. && plane.throttle==1.,"Taxi steering or power retention is incorrect");
}

void takeoff(int type,bool rotate){
    FixedWing plane;
    plane.reset(type,{0.,0.,1470.});
    const double runwayStart=plane.position.z;
    int tick=0;
    for(;tick<60*120 && plane.grounded && !plane.failed;++tick){
        const FlightInput input{tick<450?1.:0.,rotate?1.:0.,0.,false};
        plane.step(input,step,0.,on_runway(plane));
        check(!plane.grounded || plane.position.y==0.,"Airborne altitude applied during takeoff roll");
    }
    const auto v=plane.speed, distance=runwayStart-plane.position.z;
    check(!plane.grounded && !plane.failed && v>60. && v<95. && distance>500. && distance<2200. &&
          tick>1800,"Takeoff did not require a realistic ground roll");
    run(plane,24*120,{},false);
    check(!plane.grounded && !plane.failed && plane.position.y>90. && plane.speed>v &&
          plane.gear<.01 && plane.flaps<.05 && std::abs(plane.heading)<1.e-9,
          "Departure climb or automatic gear/flap retraction failed");
    std::cout<<(type?"Trident":"A320")<<(rotate?" manual":" automatic")
             <<" rotation "<<tick*step<<" s / "<<distance<<" m / "<<v<<" m/s\n";
}

void cruise(int type){
    FixedWing plane;
    const double startSpeed=type?150.:145.;
    plane.reset(type,{0.,850.,0.},0.,startSpeed);
    run(plane,20*120,{},false);
    check(plane.gear==0. && plane.flaps==0. && !plane.stalled() && std::abs(plane.position.y-850.)<1. &&
          std::abs(plane.speed-startSpeed)<1. && plane.position.z<-2800.,"Hands-off cruise was unstable");
    const auto saved=plane.encode();
    auto left=plane;
    run(plane,6*120,{0.,.3,1.},false);
    run(left,6*120,{0.,0.,-1.},false);
    check(plane.bank>25. && plane.heading>7. && plane.heading<95. && plane.position.x>20. &&
          plane.position.y>856.,"Banked right turn or elevator failed");
    check(left.bank< -25. && left.heading>265. && left.heading<353. && left.position.x< -20.,
          "Banked left turn direction failed");
    run(plane,8*120,{},false);
    check(std::abs(plane.bank)<1. && !plane.failed,"Roll assistance did not return the wings to level");

    FixedWing brake,coast;
    brake.decode(saved);coast.decode(saved);
    run(brake,8*120,{0.,0.,0.,true},false);
    run(coast,8*120,{},false);
    check(!brake.grounded && !brake.failed && brake.speed<coast.speed-7.,"Airbrake failed to increase drag");
}

void approach(int type){
    FixedWing plane;
    plane.reset(type,{0.,100.,4100.},0.,type?86.:80.);
    int stepNo=0;
    double descent{};
    for(;stepNo<60*120 && !plane.grounded;++stepNo){
        const auto altitude=plane.position.y;
        const double stick=altitude>20.?-.24:altitude>8.?-.12:0.;
        descent=plane.vertical;
        plane.step({stepNo<240?.2:0.,stick,0.,false},step,0.,on_runway(plane));
    }
    check(plane.grounded && !plane.failed && plane.position.y==0. && plane.vertical==0. &&
          plane.gear>.99 && plane.flaps>.99 && on_runway(plane) && descent<-.5,
          "A stable approach did not touch down on the runway");
    std::cout<<(type?"Trident":"A320")<<" touchdown "<<stepNo*step<<" s / "<<descent<<" m/s sink\n";
    for(int i=0;i<3600 && plane.speed>0.;++i)
        plane.step({-1.,0.,0.,true},step,0.,on_runway(plane));
    check(!plane.failed && plane.grounded && plane.speed==0. && on_runway(plane),"Aircraft did not stop on pavement");
}

void propulsion(int type){
    FixedWing base;base.reset(type,{-27000.,5400.,-24000.},311.43,180.);
    const int count=base.engine_count();
    check(count==2+type && !base.engine_out() && base.propulsion().yaw==0.,"station layout");
    const double initial=base.spool();
    auto left=base,right=base;
    left.set_engine_out(1,true);right.set_engine_out(count,true);
    check(!left.failed && left.engine(1).spool==initial && left.propulsion().yaw==0.,"spool discontinuity");
    run(left,240);run(right,240);
    const auto force=left.propulsion();
    const auto arm=left.engine_arm(count);
    const double unit=force.gross/(left.spool()*count);
    check(force.drag>0. && force.net()<base.propulsion().net() && force.yaw<0. &&
          std::abs(force.yaw-arm*(unit*(left.engine(1).spool-left.engine(count).spool)-force.drag))<1.e-7,
          "Moment and windmill drag do not balance");
    check(std::abs(left.heading+right.heading-2.*base.heading)<1.e-7 && left.heading<base.heading &&
          std::abs(left.beta()+right.beta())<1.e-8 && left.beta()>.01,"mirror yaw failed");
    auto trimmed=base;trimmed.set_engine_out(1,true);
    for(int i=0;i<240;++i){
        trimmed.step(trimmed.balance_thrust(),step,0.,false);
    }
    check(trimmed.pedal()>0. && std::abs(trimmed.beta())<.05*left.beta(),"opposite rudder failed");
    const auto save=left.encode();
    FixedWing replay;replay.decode(save);
    check(save.starts_with("FW8 ") && replay.engine(1).offline && replay.encode()==save,"engine loss save");
    for(int i=0;i<1200;++i){
        if(i==60){replay.set_engine_out(1,false);left.set_engine_out(1,false);}
        run(left,1);run(replay,1);
        if((i%40)==0)check(replay.encode()==left.encode(),"release replay");
    }
    check(!left.engine_out() && left.engine(1).spool>.99*initial && left.propulsion().drag<5.,"engine restart");
    auto all=base;
    for(int i=1;i<=count;++i)all.set_engine_out(i,true);
    run(all,600);
    check(!all.failed && all.spool()<.001 && all.speed<base.speed && all.propulsion().net()<0. &&
          all.propulsion().yaw==0. && std::abs(all.yaw_rate())<1.e-7,"powerless glide");
    auto split=base;
    split.select_engine(1);run(split,150,{1.});
    check(split.engine(1).lever>initial+.39 && split.engine(count).spool==initial &&
          split.propulsion().yaw>0. && split.heading>base.heading,"split not independent");
    if(type){
        auto centre=base;centre.set_engine_out(2,true);run(centre,480);
        check(centre.propulsion().yaw==0. && centre.speed<base.speed && centre.engine(1).spool==initial &&
              std::abs(centre.heading-base.heading)<1.e-9,"centre engine yaw");
    }
    split.set_lever(count,.88);
    const double before=split.throttle;
    split.select_engine(0);
    check(split.engine(1).lever==before && split.engine(count).lever==before &&
          split.engine(count).spool==initial,"link jumped spool");
    replay.decode(split.encode());check(split.encode()==replay.encode(),"linked transient save");
    for(auto damaged:{save+" 0",save.substr(0,save.rfind(' '))+" 2",save.substr(0,save.rfind(' ')),save+" "}) {
        bool refused=false;
        try{replay.decode(damaged);}catch(const std::invalid_argument&){refused=true;}
        check(refused && replay.encode()==split.encode(),"malformed engine data committed");
    }
    for(int station:{-1,0,count+1}){
        bool refused=false;
        try{split.set_engine_out(station,true);}catch(const std::invalid_argument&){refused=true;}
        check(refused && replay.encode()==split.encode(),"bad engine station committed");
    }
    auto ground=base;ground.reset(type,{});ground.set_engine_out(1,true);
    run(ground,120);
    check(ground.heading==0. && ground.speed==0.,"stationary pivot");
    run(ground,1200,{1.});
    check(ground.grounded && ground.speed>1. && ground.yaw_rate()<0. && ground.heading>300.,"asymmetric ground roll");
    replay.decode(ground.encode());check(replay.encode()==ground.encode(),"ground yaw restore");
    ground.impact();replay.decode(ground.encode());
    check(ground.failed && replay.spool()==0. && !replay.engine_out(),"impact power state");
    std::cout<<"PASS propulsion type="<<type<<" lostYawNm="<<force.yaw<<" windmillN="<<force.drag
             <<" oppositePedal="<<trimmed.pedal()<<" mirror, glide, spool, save, ground and restart\n";
}

void failures(int type){
    FixedWing low;
    low.reset(type,{0.,12.,0.},0.,1.);
    run(low,120,{1.,1.,1.},false);
    check(low.position.y<10. && low.vertical< -4. && low.stalled(),
          "Low speed flight hung in the air");
    run(low,120,{1.,1.,1.},false);
    check(low.failed && low.grounded && low.position.y==0. && low.speed==0.,"Sea impact must fail");
    const auto frozen=low.encode();
    run(low,240,{1.,1.,1.},true);
    check(low.encode()==frozen,"Crashed ground movement changed the state");

    FixedWing hard;
    hard.reset(type,{0.,15.,0.},0.,90.);
    hard.vertical=-12.;
    run(hard,350,{0.,-.55,0.},true);
    check(hard.failed,"An unsafe runway impact was accepted");

    FixedWing taxi;
    taxi.reset(type,{0.,0.,0.});
    run(taxi,1,{},false);
    check(taxi.failed,"Off-runway ground contact was accepted");
}

void indicated_speed(int type){
    FixedWing plane;
    plane.reset(type,{0.,0.,0.},0.,180.);
    check(std::abs(plane.equivalent_speed()-180.)<.00001,"Sea-level EAS does not match TAS");
    plane.reset(type,{0.,5400.,0.},0.,180.);
    const auto indicated=plane.equivalent_speed();
    check(std::abs(indicated-136.530777)<.00001 && plane.true_speed()==180.,
          "5400 m EAS density adjustment missing");
    for(double east:{-8.,8.}) for(double north:{-5.,5.}){
        plane.set_wind(east,north);
        check(plane.equivalent_speed()==indicated && std::abs(plane.ground_speed()-180.)>1.,
              "Wind changed indicated speed rather than ground speed");
    }
    plane.impact();
    check(plane.equivalent_speed()==0.,"Impact did not clear indicated speed");
}

void wind_vectors(int type){
    for(double course:{0.,180.}) for(double east:{-8.,8.}){
        FixedWing plane;
        plane.reset(type,{0.,850.,0.},course,145.);
        auto still=plane;
        plane.set_wind(east,0.);
        const auto initial=plane.velocity();
        check(std::abs(initial.x-east)<1.e-9 && std::abs(plane.ground_speed()-std::hypot(145.,east))<1.e-9 &&
              plane.true_speed()==still.true_speed(),"Wind changed pitot speed instead of ground vector");
        run(plane,240,{},false);
        run(still,240,{},false);
        check(std::abs(plane.position.x-still.position.x-2.*east)<1.e-8 &&
              std::abs(plane.speed-still.speed)<1.e-8 &&
              std::abs(plane.position.y-still.position.y)<1.e-8,"Airloads differed in steady lateral wind");
        plane.reset(type,{0.,850.,0.},course,145.);
        plane.set_wind(east,0.);
        plane.heading=plane.heading_for_track(course);
        check(std::abs(plane.velocity().x)<1.e-9 && std::abs(std::remainder(plane.track()-course,360.))<1.e-9 &&
              std::remainder(plane.heading-course,360.)*east*(course==0.?1.:-1.)<0.,"Incorrect crab angle or track");
    }

    FixedWing parked;
    parked.reset(type,{0.,0.,0.},180.);
    parked.set_wind(8.,-5.);
    run(parked,480,{0.,1.,1.});
    check(parked.position==ge::math::Vec3{} && parked.velocity()==ge::math::Vec3{} && parked.heading==180. &&
          parked.ground_speed()==0. && std::abs(parked.true_speed()-std::hypot(8.,5.))<1.e-9,
          "Parked aircraft drifted in the wind");
    auto saved=parked.encode();
    for(auto bad:{31.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){
        bool rejected=false;
        try{parked.set_wind(bad,5.);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected && parked.encode()==saved,"Invalid wind mutated state");
    }
    parked.set_wind(18.,24.);
    check(parked.wind()==ge::math::Vec3{18.,0.,-24.},"30 m/s wind boundary was not accepted");
}

double windy_takeoff(int type,double course,double longitudinal,double east){
    FixedWing plane;
    const double direction=course==0.?1.:-1.;
    plane.reset(type,{0.,0.,1470.*direction},course);
    plane.set_wind(east,longitudinal*direction);
    const double origin=plane.position.z;
    ge::math::Vec3 prior;
    for(int i=0;i<6500 && plane.grounded && !plane.failed;++i){
        prior=plane.velocity();
        plane.step({i<450?1.:0.},step,0.,on_runway(plane));
    }
    const auto release=plane.velocity();
    check(!plane.grounded && !plane.failed && std::abs(release.x-prior.x)<.12 &&
          std::abs(release.z-prior.z)<.12,"Ground velocity jumped at lift-off");
    check(std::abs(plane.position.x)<.01,"Ground roll drifted across the runway");
    if(east!=0.)check(std::abs(plane.true_speed()-plane.ground_speed())>.06,"Airspeed not captured at lift-off");
    return std::abs(plane.position.z-origin);
}

void wind_approaches(int type){
    for(double course:{0.,180.}){
        const double up=windy_takeoff(type,course,-5.,8.),down=windy_takeoff(type,course,5.,-8.);
        check(up+180.<down,"Tailwind did not increase the required takeoff roll");
        std::cout<<(type?"Trident":"A320")<<" "<<course<<" deg headwind/tailwind roll "<<up<<"/"<<down<<" m\n";
        for(double east:{-8.,8.}){
            FixedWing plane;
            const double direction=course==0.?1.:-1.;
            plane.reset(type,{0.,100.,4100.*direction},course,type?86.:80.);
            const double along=east>0.?5.:-5.;
            plane.set_wind(east,along*direction);
            plane.heading=plane.heading_for_track(course);
            const double crab=std::abs(std::remainder(plane.heading-course,360.));
            ge::math::Vec3 before;
            for(int i=0;i<7000 && !plane.grounded;++i){
                const double stick=plane.position.y>20.?-.24:plane.position.y>8.?-.12:0.;
                before=plane.velocity();
                plane.step({i<240?.2:0.,stick,0.,false},step,0.,on_runway(plane));
            }
            const auto v=plane.velocity();
            check(plane.grounded && !plane.failed && on_runway(plane) && plane.gear>.99 &&
                  std::abs(std::remainder(plane.heading-course,360.))<crab*.75 &&
                  std::abs(v.x-before.x)<.12 && std::abs(v.z-before.z)<.12,"Crosswind decrab or touchdown continuity failed");
            for(int i=0;i<3600 && plane.ground_speed()>0.;++i)
                plane.step({-1.,0.,0.,true},step,0.,on_runway(plane));
            check(!plane.failed && plane.ground_speed()==0. && on_runway(plane),"Crosswind landing left the runway");
        }
    }
}

void wind_persistence(int type){
    FixedWing plane;
    plane.reset(type,{5.,40.,-23.},44.,105.);
    plane.set_wind(-8.,5.);
    run(plane,125,{-.1,.3,.4},false);
    const auto snapshot=plane.encode();
    FixedWing restored;
    restored.decode(snapshot);
    check(restored.encode()==snapshot && restored.wind()==ge::math::Vec3{-8.,0.,-5.},"FW4 lost wind");
    run(plane,413,{0.,-.15,-.4},false);
    run(restored,413,{0.,-.15,-.4},false);
    check(restored.encode()==plane.encode(),"Wind replay differed after restore");
    const auto position=restored.position;
    const auto pitch=restored.pitch,bank=restored.bank,heading=restored.heading;
    restored.impact();
    check(restored.failed && !restored.grounded && restored.position==position && restored.pitch==pitch &&
          restored.bank==bank && restored.heading==heading && restored.velocity()==ge::math::Vec3{} &&
          restored.true_speed()==0.,"Impact changed pose or still allowed movement");
    plane.decode(restored.encode());
    check(plane.failed && !plane.grounded && plane.position==position,"Airborne impact did not reload");

    FixedWing legacy;
    legacy.reset(type,{5.,100.,-23.},44.,120.);
    // FW1 had no sideslip. Generate a straight, calm reference for the upgrade.
    run(legacy,201,{.1,.2,0.});
    auto version2=legacy.encode();
    for(int i=0;i<22+4*legacy.engine_count();++i)version2.resize(version2.rfind(' '));
    version2.replace(0,3,"FW2");
    for(int i=0;i<6;++i)version2.resize(version2.rfind(' '));
    restored.decode(version2);
    check(restored.pitch_rate()==0. && restored.roll_rate()==0. && restored.spoilers()==0. &&
          restored.trim()==restored.flaps,"FW2 upgrade did not initialize actuators");
    const auto upgraded=restored.encode();
    auto fixture=version2;
    fixture.replace(0,3,"FW1");
    for(int i=0;i<4;++i) fixture.resize(fixture.rfind(' '));
    restored.decode(fixture);
    check(restored.encode()==upgraded && restored.wind()==ge::math::Vec3{},"FW1 decode did not supply calm defaults");
}

void axes_and_moments(){
    using namespace ge::physics::aircraft;
    const Vec3 w{.32,-.25,.15};
    for(double roll:{-.71,0.,.63})for(double pitch:{-.4,0.,.48})for(double yaw:{.1,3.14,6.2}){
        const auto body=Frame::at({roll,pitch,yaw});
        check(length(body.world(body.local(w))-w)<1.e-12 &&
              length(body.angle_rates(body.body_rates(w))-w)<1.e-12 &&
              length(cross(body.nose,body.right)-body.down)<1.e-12,"Nonorthogonal aircraft frame");
        for(auto v:{Vec3{},body.right*80.,Vec3{-100.,-5.,7.},Vec3{2.,-60.,.1},body.nose*180.}){
            const auto air=Flow::at(body,v);
            const auto load=air.force(3200.,400.,-800.);
            check(length(air.along*length(v)-v)<1.e-9 && std::abs(dot(load,air.along)+400.)<1.e-8 &&
                  std::abs(dot(load,air.side)+800.)<1.e-8 && std::abs(dot(load,air.lift)-3200.)<1.e-8,
                  "Wind axes failed to separate drag, lift and side force");
        }
    }
    const Inertia tensor{2.18e6,4.45e6,5.94e6};
    const auto accel=tensor.derivative({.3,.2,.1},{0.,0.,0.});
    check(accel.x<0. && accel.y>0. && accel.z<0.,"Gyroscopic terms absent or reversed");
    auto rate=w;
    const double energy=dot(rate,tensor.momentum(rate)),angular=length(tensor.momentum(rate));
    double worstEnergy=0.,worstAngular=0.;
    for(int i=0;i<7200;++i){
        rate=tensor.advance(rate,{},step);
        worstEnergy=std::max(worstEnergy,std::abs(dot(rate,tensor.momentum(rate))/energy-1.));
        worstAngular=std::max(worstAngular,std::abs(length(tensor.momentum(rate))/angular-1.));
    }
    std::cout<<"Free rotation 60 s max energy error="<<worstEnergy<<" momentum norm error="<<worstAngular<<'\n';
    check(worstEnergy<2.e-6 && worstAngular<2.e-6 && length(w-rate)>.05,"Free rotation conservation");
    check(length(tensor.advance({},tensor.momentum({0.,0.,1.}),.1)-Vec3{0.,0.,.1})<1.e-12,
          "Constant principal-axis moment response");
}

void pedals(int type){
    FixedWing right,left;
    right.reset(type,{0.,1250.,0.},0.,145.);left=right;
    FlightInput r{},l{};r.rudder=1.;l.rudder=-1.;
    run(right,1,r,false);run(left,1,l,false);
    check(right.pedal()>0. && right.pedal()<.03 && right.yaw_rate()>0. && right.heading<.01,
          "Instantaneous yaw or missing rudder moment");
    run(right,89,r,false);run(left,89,l,false);
    std::cout<<(type?"Trident":"A320")<<" pedal .75s yaw="<<right.yaw_rate()<<" beta="<<right.beta()
             <<" heading="<<right.heading<<" track="<<std::remainder(right.track(),360.)<<" roll="<<right.bank<<'\n';
    check(right.heading>1. && right.beta()<-.5 && right.pedal()==1. && right.yaw_rate()>0. &&
          std::abs(std::remainder(right.heading+left.heading,360.))<1.e-8 &&
          std::abs(right.bank+left.bank)<1.e-8 && std::abs(right.position.x+left.position.x)<1.e-8 &&
          std::abs(right.beta()+left.beta())<1.e-8,"Rudder symmetry or decoupled track");
    const auto oldHeading=right.heading;
    run(right,1,l,false);
    check(right.heading>oldHeading && right.pedal()>.9,"Instant rudder reversal");
    FixedWing copy;copy.decode(right.encode());
    run(right,1200,{},false);run(copy,1200,{},false);
    check(copy.encode()==right.encode() && right.pedal()==0. && std::abs(right.beta())<.1 &&
          std::abs(right.yaw_rate())<.1,"Yaw damping or checkpoint");
    right.reset(type,{});
    run(right,360,r);
    check(right.grounded && right.heading==0. && right.yaw_rate()==0. && right.speed==0.,
          "Stationary aircraft pivoted");
    right.impact();copy.decode(right.encode());
    check(copy.pedal()==0. && copy.yaw_rate()==0.,"Impact retained pedal state");
}

void transport(int type){
    // Held for the same interval, the lever, spool and actual thrust fraction
    // must not collapse to the same value. No visual state is required here.
    FixedWing spool;
    spool.reset(type,{});
    run(spool,240,{1.,0.,0.,true});
    check(std::abs(spool.throttle-.64)<1.e-9 && spool.spool()>.20 &&
          spool.spool()<.4 && spool.speed==0.,"Engine did not spool independently of the lever");
    const double rise=spool.spool();
    run(spool,480,{0.,0.,0.,true});
    check(spool.spool()>rise && spool.spool()<spool.throttle,"Spool did not converge");
    run(spool,240,{-1.,0.,0.,true});
    check(spool.throttle<1.e-9 && spool.spool()>.09,"Throttle cut erased engine lag");
    FixedWing jet;
    jet.reset(type,{0.,1250.,0.},0.,118.);
    const auto level=jet.pitch;
    jet.step({0.,.5,1.},step,0.,false);
    check(jet.bank>0. && jet.bank<.04 && jet.pitch>level && jet.pitch-level<.01 &&
          jet.pitch_rate()>0. && jet.roll_rate()>0.,"Attitude jumped instantly to commanded rate");
    run(jet,59,{0.,.5,1.},false);
    const double first=jet.bank,rate=jet.roll_rate(),angle=jet.pitch;
    check(first>2. && first<16. && jet.sideslip()>0.,"Inertia or adverse yaw missing");
    jet.step({0.,-.5,-1.},step,0.,false);
    check(jet.bank>first && jet.pitch>angle && jet.roll_rate()<rate,
          "Reversing input instantaneously reversed angular momentum");
    auto checkpoint=jet.encode();
    FixedWing replay;replay.decode(checkpoint);
    run(jet,240,{0.,-.5,-1.},false);
    run(replay,240,{0.,-.5,-1.},false);
    check(jet.bank<0. && jet.encode()==replay.encode(),"Reversal failed after recovery");
    FixedWing braking;
    braking.reset(type,{0.,500.,0.},0.,145.);
    auto clean=braking;
    run(braking,24,{0.,0.,0.,true},false);run(clean,24,{},false);
    check(braking.spoilers()>.3 && braking.spoilers()<.4 && braking.speed<clean.speed &&
          braking.vertical<clean.vertical,"Spoiler did not progressively reduce lift and add drag");
    run(braking,60,{},false);
    check(braking.spoilers()==0.,"Spoiler failed to retract");
    FixedWing near;
    near.reset(type,{0.,6.,0.},0.,104.);
    auto far=near;
    near.step({},step,0.,true);far.step({},step,-500.,true);
    check(near.speed>far.speed && near.vertical>far.vertical,"Ground effect missing");
    FixedWing landing;
    landing.reset(type,{0.,100.,0.},0.,type?86.:80.);
    run(landing,240,{.2,-.24,0.},false);
    check(landing.flaps>0. && landing.flaps<1. && landing.gear>0. && landing.gear<1. &&
          landing.trim()>0. && landing.trim()<landing.flaps,"High lift deployment lost trim lag");
    replay.decode(landing.encode());
    run(landing,1080,{0.,-.24,0.},false);run(replay,1080,{0.,-.24,0.},false);
    check(landing.flaps==1. && landing.trim()==1. && landing.encode()==replay.encode(),
          "Automatic trim did not settle or did not restore");
    std::cout<<(type?"Trident":"A320")<<" transport lever=0.64 spool2="<<rise
             <<" spoolCut2="<<spool.spool()<<" bankHalf="<<first<<" rollRateHalf="<<rate
             <<" deltaPitchHalf="<<angle-level<<" groundDeltaVz="<<near.vertical-far.vertical<<"\n";
}

void persistence(int type){
    FixedWing plane;
    plane.reset(type,{0.,850.,0.},359.,145.);
    run(plane,333,{.2,.6,.7,true},false);
    const auto save=plane.encode();
    check(save.size()<1024 && save.find('\n')==save.npos,"Fixed-wing save format is not a single short line");
    FixedWing restored;
    restored.decode(save);
    check(restored.encode()==save && restored.type()==type,"Fixed-wing encoding round trip");
    run(plane,701,{-.1,-.1,.2,false},false);
    run(restored,701,{-.1,-.1,.2,false},false);
    check(restored.encode()==plane.encode(),"Replay after load changed");
    const auto current=restored.encode();
    for(auto damaged:{std::string{},save+" 0",save+"\n","FW5"+save.substr(3),"FW3"+save.substr(3),"FW2"+save.substr(3),save.substr(0,save.rfind(' '))+" 1.01","FW1 9"+save.substr(5)}){
        bool rejected=false;
        try{restored.decode(damaged);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected && restored.encode()==current,"Invalid save changed the airplane");
    }
    bool rejected=false;
    try{restored.step({},std::numeric_limits<double>::infinity(),0.,false);}
    catch(const std::invalid_argument&){rejected=true;}
    check(rejected && restored.encode()==current,"Invalid step changed the airplane");
}
void panels(int type){
    using namespace ge::physics;
    const auto& mesh=shape::aircraft[type];
    FixedWing jet;jet.reset(type,{-27000.,5400.,-24000.},311.43,180.);
    const auto level=jet.wing_loads();
    double area=0.,moment=0.;
    for(int i=0;i<WingLoads::count;++i){
        const auto& s=mesh.stations[i];
        const auto& r=level.right[i];const auto& l=level.left[i];
        check(s.y>0. && s.leading>s.trailing && s.area>0. && r.y==s.y && l.y==-s.y &&
              r.area==s.area && l.area==s.area && r.lift==l.lift,"Mesh station correspondence");
        check(std::abs(r.alpha-jet.attack()-s.incidence+mesh.incidence)<1.e-7,"Local incidence mismatch");
        area+=2.*r.area;
        moment+=2.*s.area*(.75*s.leading+.25*s.trailing);
    }
    check(std::abs(area-mesh.area)<1.e-7 && std::abs(moment/area-mesh.quarter)<1.e-7 &&
          level.roll==0. && level.yaw==0. && level.separated()==0.,"Area or balance mismatch");
    auto flapped=jet;
    flapped.set_flap_mode(1);
    run(flapped,300,{},false);
    const auto lift=flapped.wing_loads();
    check(flapped.flaps==.5 && lift.flapLift>0.,"Flap servo");
    auto other=jet;
    run(other,1,{0.,0.,1.},false);
    const auto deflected=other.wing_loads();
    check(deflected.controlRoll>0. && deflected.leftLift>deflected.rightLift,"Wrong aileron sense");
    for(int i=0;i<WingLoads::count;++i){
        const auto& s=mesh.stations[i];
        check((lift.left[i].flapLift>0.)==(s.flapArea+s.slatArea>0.),"Flap footprint");
        check((deflected.left[i].rollLift>0.)==(s.rollArea>0.) &&
              (deflected.right[i].rollLift<0.)==(s.rollArea>0.),"Aileron footprint");
    }
    flapped.set_engine_out(1,true);run(flapped,30,{},false);
    check(flapped.surfaces().phase[0]!=flapped.surfaces().phase[1],"Rotor coupling");
    other.decode(flapped.encode());
    run(other,60,{},false);run(flapped,60,{},false);
    check(other.encode()==flapped.encode() && other.flap_mode()==1,"Surface replay");
    other=jet;
    run(jet,45,{0.,0.,1.},false);run(other,45,{0.,0.,-1.},false);
    const auto w=jet.wing_loads(),opposite=other.wing_loads();
    const auto passive=jet.wing_loads(0.,true);
    check(passive.rightLift>passive.leftLift && passive.roll<0. && std::abs(w.roll+opposite.roll)<1.e-5 &&
          std::abs(w.rightLift-opposite.leftLift)<1.e-5,"Section roll damping or mirror response");
    ge::math::Vec3 force{},torque{};
    for(const auto* side:{&w.left,&w.right})for(int i=0;i<WingLoads::count;++i){
        const auto& s=mesh.stations[i];const auto& strip=(*side)[i];
        force=force+strip.force;
        torque=torque+ge::math::cross({.75*s.leading+.25*s.trailing-mesh.quarter,strip.y,
                                      mesh.height-s.height},strip.force);
    }
    check(ge::math::length(w.force-force)<1.e-6 &&
          ge::math::length(torque-ge::math::Vec3{w.roll,w.pitch,w.yaw})<1.e-6,"Panel torque sum");
    bool partial=false;
    for(double a=5.;a<=27.;a+=.1){
        other.pitch=a;
        const double separated=other.wing_loads().separated();
        if(separated>0. && separated<.999){partial=true;break;}
    }
    check(partial,"Missing partial separation");
    for(auto name:loadNames)check(valid_load(type,load_preset(type,name)),"Invalid load preset");
    jet.select_engine(jet.engine_count());jet.set_engine_out(jet.engine_count(),true);
    run(jet,48,{},false);other.decode(jet.encode());
    run(jet,60,{},false);run(other,60,{},false);
    check(jet.encode()==other.encode() && jet.engine_out(),"Section replay after engine loss");
    jet.reset(type,{});
    run(jet,7200,{1.},true);
    check(!jet.failed && !jet.grounded && jet.position.y>40.,"Airframe takeoff");
    std::cout<<"PANELS "<<mesh.id<<" area="<<area<<" moment="<<w.roll<<" partial and mirror PASS\n";
}
void engine_data(){
    using namespace ge::physics;
    constexpr std::string_view models[]{"LEAP-1A26","Spey Mk 511-5","AL-31F","R-15BD-300","NK-12M"};
    constexpr double ratedN[]{120640.,50709.73,75217.01,86298.52,0.};
    constexpr double boostN[]{0.,0.,122583.125,109834.48,0.};
    static_assert(std::size(models)==aircraftCount);
    for(int type=0;type<aircraftCount;++type){
        FixedWing craft;
        craft.reset(type,{});
        auto& spec=shape::powerplants[type];
        const double staticN=craft.available_thrust();
        check(craft.engine_model()==models[type] && spec.count==craft.engine_count(),"Engine identity");
        check(std::abs(spec.rated-ratedN[type])<.01 && std::abs(spec.wet-boostN[type])<.01,"Published unit conversion");
        if(!type)check(spec.continuous==118680.,"LEAP maximum continuous rating");
        if(type==4){
            check(std::abs(spec.equivalent-11032481.25)<.01 && std::abs(spec.diameter[0]-5.600)<.01,"NK-12M rating");
            const double disk=.25*std::numbers::pi_v<double>*spec.diameter[0]*spec.diameter[0];
            for(double speed:{0.,10.,80.,160.,240.}){
                auto air=AirData::sample(0.,speed);
                craft.reset(type,{},0.,speed);
                const double t=craft.available_thrust();
                const double vi=.5*(std::sqrt(speed*speed+2.*t/(air.density*disk))-speed);
                const double ratio=t*(speed+vi)/spec.equivalent;
                check(t>0. && t<=staticN && ratio>.50 && ratio<.86 && (speed!=0. || std::abs(ratio-.72)<1.e-5),
                      "Propeller momentum and energy");
            }
        }else check(std::abs(staticN-ratedN[type])<.02,"Static thrust per engine");
        for(int i=1;i<=craft.engine_count();++i){
            check(craft.engine_arm(i)==-craft.engine_arm(craft.engine_count()+1-i),"Mirror axis");
            if(i>1)check(craft.engine_arm(i)>craft.engine_arm(i-1),"Engine order");
            craft.reset(type,{0.,5400.,0.},0.,180.);
            craft.set_engine_out(i,true);run(craft,240,{},false);
            const auto yaw=craft.propulsion().yaw;
            check(craft.engine_arm(i)==0.?yaw==0.:yaw*craft.engine_arm(i)>0.,"Engine yaw sign");
            FixedWing restored;restored.decode(craft.encode());
            check(restored.engine_model()==models[type] && restored.engine(i).offline,"Outage restore");
        }
        std::cout<<"PASS MOTOR "<<models[type]<<" stations="<<spec.count<<" per_station_N="<<staticN
                 <<" wet_N="<<spec.wet<<" equivalent_W="<<spec.equivalent<<" mirror, individual cut, restore\n";
    }
}
void air_instruments(){
    using namespace ge::physics;
    const auto sea=AirData::sample(0.,0.);
    check(sea.mach==0. && sea.calibrated==0. && sea.pressure==101325. &&
          std::abs(sea.sound-340.294)<.001,"ISA sea level");
    for(auto [h,p,t]:{std::array{11000.,22632.06,216.65},std::array{20000.,5474.89,216.65},
                      std::array{32000.,868.02,228.65}}){
        auto a=AirData::sample(h,300.);
        check(std::abs(a.pressure-p)<.1 && std::abs(a.kelvin-t)<1.e-8 &&
              std::abs(a.dynamic-.6125*a.equivalent*a.equivalent)<1.e-8,"Atmosphere layers");
        check(std::abs(AirData::sample(h-.001,300.).calibrated-AirData::sample(h+.001,300.).calibrated)<.001,
              "Atmosphere discontinuity");
    }
    // Tabulated perfect-gas total/static pressure at M1, pitot/static after M2 shock.
    auto sonic=AirData::sample(0.,sea.sound),high=AirData::sample(0.,2.*sea.sound);
    check(std::abs(sonic.impact/sea.pressure-.89292916)<1.e-7 &&
          std::abs(high.impact/sea.pressure-4.6404408)<1.e-7,"Pitot shock");
    for(double mach:{.0001,.6,.999999,1.,1.000001,1.03,1.5,2.8,3.2}){
        const auto speed=mach*sea.sound;
        check(std::abs(AirData::sample(0.,speed).calibrated-speed)<1.e-8,"CAS inverse");
    }
    FixedWing jet;
    jet.reset(0,{0.,10000.,0.},0.,230.);
    const auto at=jet.air_data();
    check(at.equivalent<at.calibrated && at.calibrated<jet.true_speed() &&
          jet.equivalent_speed()==at.equivalent && jet.indicated_speed()==at.calibrated,"EAS/CAS/TAS ordering");
    jet.set_wind(0.,12.);check(jet.air_data().impact==at.impact,"Wind initialization");
    jet.update_wind(0.,-12.);check(jet.indicated_speed()>at.calibrated,"Wind update");
    for(int type:{0,1,4}){
        jet.reset(type,{});
        bool refused=false;
        try{jet.arm_reheat(true);}catch(const std::invalid_argument&){refused=true;}
        check(refused && !jet.reheat_armed(),"Unsupported reheat");
    }
    std::cout<<"PASS air instruments ISA, M1/M2 pitot, CAS inversion, EAS, wind and eligibility\n";
}
void reheat(int type){
    using namespace ge::physics;
    FixedWing wet,dry,copy;
    wet.reset(type,{0.,13000.,0.},0.,245.);
    wet.set_lever(1,1.);wet.set_lever(2,1.);wet.select_engine(0);
    dry=wet;wet.arm_reheat(true);
    run(wet,5,{},false);check(wet.engine(1).reheat<.1,"Instant augmentation");
    run(wet,715,{},false);run(dry,720,{},false);
    check(wet.engine(1).reheat>.98 && wet.propulsion().gross>dry.propulsion().gross &&
          wet.fuel_used()>dry.fuel_used() && wet.true_speed()>dry.true_speed(),"Wet vs dry");
    copy.decode(wet.encode());copy.set_engine_out(1,true);
    check(copy.engine(1).reheat==0. && copy.engine(2).reheat>.98 && copy.propulsion().yaw<0.,"Failed boost");
    wet.arm_reheat(false);run(wet,60,{},false);
    check(wet.engine(2).reheat==0.,"Disarm");
    wet.reset(type,{0.,18000.,0.},0.,type==2?710.:855.);
    wet.set_lever(1,1.);wet.set_lever(2,1.);wet.select_engine(0);wet.arm_reheat(true);
    for(int k=0;k<120*45 && !wet.heat_limited();++k)run(wet,1,{},false);
    check(wet.heat_limited() && wet.heat()==1. && wet.speed_warning()>1.,"Missing heat trip");
    run(wet,60,{},false);
    check(!wet.engine(1).reheat && wet.reheat_armed() && wet.heat_limited(),"Protection not cutting");
    copy.decode(wet.encode());
    for(int k=0;k<120*40 && wet.heat_limited();++k){run(wet,1,{},false);run(copy,1,{},false);}
    check(!wet.heat_limited() && wet.heat()<=.45 && wet.encode()==copy.encode(),"Cooling replay");
    run(wet,120,{},false);check(wet.engine(2).reheat>.98,"Automatic relight");
    wet.impact();copy.decode(wet.encode());
    check(!copy.reheat_armed() && copy.heat()==0. && !copy.engine(1).reheat,"Impact");
    wet.reset(type,{0.,13000.,0.},0.,245.,load_preset(type,"reserve"));
    wet.arm_reheat(true);run(wet,1440,{1.},false);
    check(wet.starved() && !wet.reheat_armed() && !wet.engine(2).reheat && wet.propulsion().gross==0.,"Fuel cutoff");
    auto base=wet.encode();
    for(int i=0;i<5;++i)base.resize(base.rfind(' '));
    for(auto suffix:{" 1 0 0 0 0"," 0 1 0 0 0"," 0 0 1 0 0"," 0 0 0 0 0.5"," 0 0 -1 0 0"}){
        const auto good=copy.encode();bool rejected=false;
        try{copy.decode(base+suffix);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected && copy.encode()==good,"Invalid boost state accepted");
    }
    std::cout<<"PASS reheat "<<type<<" trip, restore, cooling, relight, individual fuel/engine cuts and impact\n";
}
}

int main() try{
    engine_data();air_instruments();reheat(2);reheat(3);
    for(int type=0;type<ge::physics::aircraftCount;++type)panels(type);
    axes_and_moments();
    potable_loading();
    for(int type=0;type<2;++type){
        loading(type);
        propulsion(type);
        pedals(type);
        transport(type);
        stationary(type);
        takeoff(type,false);
        takeoff(type,true);
        cruise(type);
        approach(type);
        failures(type);
        persistence(type);
        indicated_speed(type);
        wind_vectors(type);
        wind_approaches(type);
        wind_persistence(type);
    }
    std::cout<<"FixedWing PASS / both types / zero-speed controls / physical lift and stall / right and left turns / safe landing and brake / failure lockdown / deterministic restore / wind vectors and crab / wind takeoff and touchdown / FW1 + FW2 + FW3 + FW4 + FW5 + FW6 + FW7 + FW8 + impact / sea-level and 5400 m equivalent speed\n";
    return 0;
}catch(const std::exception& error){
    std::cerr<<error.what()<<'\n';
    return 1;
}
