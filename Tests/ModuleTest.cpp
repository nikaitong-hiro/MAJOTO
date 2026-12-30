#include "Physics/Mode.hpp"
#include "Physics/Electric.hpp"
#include "Physics/Thermal.hpp"
#include "Physics/FlightSystems.hpp"
#include "Physics/FlightSound.hpp"
#include "Physics/Lab.hpp"
#include "Physics/Nuclear.hpp"
#include "Physics/Shallow.hpp"
#include "World/Celestial.hpp"
#include <iostream>
#include "Physics/Process.hpp"
#include "Physics/Radio.hpp"
#include "Physics/Alternating.hpp"

int main(){
    using namespace ge::physics;
#if MAJOTO_HAS_FISSION
    if(!exhibit::fission(95,0).balanced())return 9;
#endif
#if MAJOTO_HAS_FUSION
    if(!exhibit::fusion(500,1).balanced())return 10;
#endif
#if MAJOTO_HAS_TRANSPORT
    if(exhibit::transport(450,55,true,0).blocked==0)return 11;
#endif
#if MAJOTO_HAS_AC
    if(ac::solve({24.,50.,12.}).amps!=2.)return 12;
#endif
#if MAJOTO_HAS_RF
    if(radio::propagate(radio::tune(1.e6,1.),0.,3.).magnitude()!=3.)return 13;
#endif
#if MAJOTO_HAS_RIGID
    std::cout<<RigidSolver{}.name()<<" ";
#endif
#if MAJOTO_HAS_LAB
    Cloth cloth;
    cloth.advance(1./120.,4);
    if(cloth.anchor_error()>1.e-8)return 1;
#endif
#if MAJOTO_HAS_SHALLOW
    if(water::channel(false,false).nx()<=0)return 2;
#endif
#if MAJOTO_HAS_NUCLEAR
    if(nuclear::evolve({},8.).parent>=nuclear::initial)return 3;
#endif
#if MAJOTO_HAS_SPACE
    if(ge::world::space::to_ecef({0.,0.,0.}).x<6.e6)return 4;
#endif
#if MAJOTO_HAS_ELECTRIC
    if(electric::solve({},1.).current!=0.)return 5;
#endif
#if MAJOTO_HAS_THERMAL
    if(thermal::equilibrium({10.,273.,2.})!=278.)return 6;
#endif
#if MAJOTO_HAS_FLIGHT
    FixedWing f;f.reset(1,{});
    if(f.engine_count()!=3)return 7;
#endif
#if MAJOTO_HAS_WEATHER
    if(!avionics::weather(f,true,0.,37.04).powered)return 8;
#endif
#if MAJOTO_HAS_SOUND
    std::array<short,128> pcm;
    ge::audio::MotorMixer{}.render(ge::audio::listen(f,false),pcm);
#endif
    std::cout<<"PASS selected physics modules\n";
}
