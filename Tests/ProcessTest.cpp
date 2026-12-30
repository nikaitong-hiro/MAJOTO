#include "Physics/Process.hpp"
#include "World/Isotopes.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace ge::physics::exhibit;
int main()try{
    ge::world::IsotopeLab a,b;
    a.pause(false);a.advance(960);a.pause(true);
    b.restore(a.save());
    for(unsigned seed:{0u,6367u,4294967295u}){
        for(std::uint64_t tick:{std::uint64_t(0),std::uint64_t(123),a.state().tick,ge::world::IsotopeLab::limit}){
            const auto s=fission(tick,seed),m=fusion(tick,seed);
            if(!s.balanced()||!m.balanced()||2*s.remaining+s.products!=2*slots||
                m.remaining+4*m.products!=4*slots)throw std::runtime_error("display inventory");
            if(std::abs(s.eventJ()-3.204353268e-11)>1.e-24||std::abs(m.eventJ()-4.282618142682e-12)>1.e-24)
                throw std::runtime_error("MeV to J");
            if(fission(tick+720,seed).completed-s.completed!=slots||
               fusion(tick+720,seed).completed-m.completed!=slots)throw std::runtime_error("event time");
            for(unsigned pos=0;pos<=10;++pos)for(bool shield:{false,true}){
                auto p=transport(tick,seed,shield,pos);
                if(p.blocked+p.moving+p.observed+p.missed!=slots||(!shield&&p.blocked))
                    throw std::runtime_error("board markers");
            }
        }
    }
    const auto x=transport(450,0,true,0),y=transport(450,0,false,0);
    if(!x.blocked||x.observed>=y.observed||a.state()!=b.state()||
       fusion(a.state().tick,a.state().seed).completed!=fusion(b.state().tick,b.state().seed).completed)
        throw std::runtime_error("screen or replay");
    std::cout<<"PASS educational event ledger, energy labels, marker masks and save restore\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
