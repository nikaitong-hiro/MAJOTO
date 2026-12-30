#include "Physics/PorousBed.hpp"
#include <iostream>
using namespace ge::physics;
using namespace ge::physics::water;
void test(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
int main()try{
    bool bad=false;
    try{WetPatch edge(3,4,.013,0.,0.);PorousBed layer(edge);}
    catch(const std::invalid_argument&){bad=true;}
    test(bad,"nonaligned patch");
    WetPatch p(16,24,-1.,-1.,.032);PorousBed layer(p);SoilBed g;
    constexpr double dt=1./120.;
    auto advance=[&](bool locked,bool drain){
        p.refresh([&](double x,double z){return g.height(x,z);});
        p.advance(dt,drain?0.:72.,drain,{4.,0.,0.});
        layer.advance(p,g,dt,!locked);
        auto s=layer.summary(p);
        test(std::abs(s.waterError)+std::abs(s.solidError)+std::abs(s.sprayError)
            +std::abs(p.residual())<1.e-10,"conservation");
        test(std::abs(g.netVolume()+s.lifted-s.settled)<1.e-10,"bed volume");
        return s;
    };
    for(int n=0;n<120;++n)advance(false,false);
    test(g.revision()==0&&layer.saturation(p,0.,0.)>0.,"no spontaneous erosion");
    auto before=p;auto copy=layer;
    for(int n=0;n<95;n++){
        layer.stir(p,0.,0.,.03);
        p.interact({{0.,0.,0.},{1.,0.,0.},{0.,0.,4.},1.,35000.,2.},dt);
        advance(false,false);
    }
    auto start=layer.summary(p);
    double away=start.suspended-p.at(8,8).s*WetPatch::area;
    test(away>1.e-7&&start.air>0.&&start.settled>0.,"offsite transport, deposits, spray");
    test(copy.summary(before).suspended==0.&&before.time()<p.time(),"snapshot independence");
    auto rev=g.revision();
    for(int n=0;n<80;n++)advance(true,false);
    test(g.revision()==rev,"locked bed");
    for(int n=0;n<1200;n++)advance(false,n>230);
    auto end=layer.summary(p);
    test(end.settled>start.settled&&p.ledger().siltOutlet>0.&&end.suspended<start.suspended,"settling and outlet");
    test(end.held<=PorousBed::storage*p.nx()*p.nz()*WetPatch::area,"finite storage");
    std::cout<<"PASS offsite "<<away<<" m3, pore "<<end.held<<" m3, lifted "<<end.lifted
        <<" settled "<<end.settled<<" escaped "<<end.escaped<<" solid error "<<end.solidError<<'\n';
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
