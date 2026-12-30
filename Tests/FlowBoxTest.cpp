#include "Physics/FlowBox.hpp"
#include "Physics/LocalWind.hpp"
#include <iostream>
#include <algorithm>
#ifdef _WIN32
#include <future>
#endif
#include <cmath>
#include <stdexcept>
using namespace ge::physics;
using V=FlowBox::V;
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
// Compare spatial samples, loads and diagnostics exactly. Exercise padding,
// the non-vector tail case, changing masks and a multi-slab deployment.
void compare(int nx,int ny,int nz){
    FlowBox ref(nx,ny,nz,.1875,FlowBox::Execution::serial),fast(nx,ny,nz,.1875);
    require(!ref.vectorized()&&(nx%8==0||!fast.vectorized()),"invalid dispatch");
    std::vector<unsigned char> mask(nx*ny*nz);
    const V start{6.,.125,-5.};
    ref.reset(start);fast.reset(start);
    for(int phase=0;phase<2;phase++){
        std::fill(mask.begin(),mask.end(),static_cast<unsigned char>(0));
        for(int z=nz/2-3;z<nz/2+2;z++)for(int y=0;y<ny/2;y++)
            for(int x=nx/2-3+phase;x<nx/2+phase;x++)mask[(z*ny+y)*nx+x]=1;
        ref.mask(mask);fast.mask(mask);
        require(ref.condition(17)==fast.condition(17),"conditioning mismatch");
        for(int i=0;i<4;i++){
            V wind{(phase?1.:-1.)*(13.+i*6),-.25,2.-i};
            auto run=[&](FlowBox& box){
                return box.advance(wind,1.125,(i%2?1.:2.)/120.,{.25,1.,.75},1+i*8);
            };
            const auto a=run(ref),b=run(fast);
            require(a.force==b.force&&a.moment==b.moment&&a.before==b.before&&a.after==b.after&&a.peak==b.peak&&
                    a.minPa==b.minPa&&a.maxPa==b.maxPa&&a.maxCourant==b.maxCourant&&a.substeps==b.substeps&&
                    a.iterations==b.iterations&&a.solids==b.solids&&a.faces==b.faces,"step report mismatch");
        }
        require(ref.wallLeak()==0.&&fast.wallLeak()==0.&&ref.divergenceRms()==fast.divergenceRms(),"face discrepancy");
        for(int z=0;z<nz;z++)for(int y=0;y<ny;y++)for(int x=0;x<nx;x++){
            auto c=ref.point(x,y,z);
            require(ref.blocked(c)==fast.blocked(c)&&ref.pressure(c)==fast.pressure(c)&&
                    ref.velocity(c)==fast.velocity(c),"cell mismatch");
            for(V delta:{V{.09375,0.,0.},V{0.,.09375,0.},V{0.,0.,.09375}}){
                const auto f=c-delta;
                require(ref.velocity(f)==fast.velocity(f),"face sample mismatch");
            }
        }
    }
    std::cout<<"PASS exact scalar comparison "<<nx<<"x"<<ny<<"x"<<nz<<" vectorized="<<fast.vectorized()<<'\n';
}
void particles(){
    using W=LocalWind;
    W::Air air{{10.,0.,0.},1.2,1.8e-5};
    const V drift{-4.,10.,1.};
    const auto wet=W::entrain({},air,.0025,1000.,1./120.);
    const auto mud=W::entrain({},air,.012,1650.,1./120.);
    require(wet.x>mud.x&&mud.x>0.&&wet.x<10.&&wet.y==0.,"parcel response");
    const double analytic=10.*(1.-std::exp(-(.75*.44*1.2*10./(1000.*.0025))/120.));
    require(std::abs(analytic-wet.x)<1.e-12,"constant drag branch");
    auto shifted=air;shifted.velocity=shifted.velocity+drift;
    require(ge::math::length(W::entrain(drift,shifted,.0025,1000.,1./120.)-drift-wet)<1.e-12,"relative frame");
    require(W::entrain(air.velocity,air,.004,1000.,.1)==air.velocity,"co-moving parcel");
    const auto low=W::entrain({},air,.0001,1000.,.001);
    const double re=1.2*10.*.0001/1.8e-5;
    const double inverse=18.*1.8e-5*(1.+.15*std::pow(re,.687))/(1000.*1.e-8);
    require(std::abs(low.x-10.*(1.-std::exp(-.001*inverse)))<1.e-12,"low Reynolds branch");
    require(W::entrain({},air,1.e-7,1000.,.1)==air.velocity,"stiff relaxation");
    int refused=0;
    try{W::entrain({},air,-.1,1000.,.1);}catch(const std::invalid_argument&){refused++;}
    try{W::entrain({},{drift,-1.,1.e-5},.0001,1000.,.1);}catch(const std::invalid_argument&){refused++;}
    require(refused==2,"parcel validation");
    std::cout<<"PASS relative wind, stiffness and both parcel regimes\n";
}
int main()try{
    particles();
    // Single vector, padded final colour group, odd dimensions and full grid.
    compare(8,4,8);compare(24,7,9);compare(19,9,17);compare(40,14,48);
#ifdef _WIN32
    // Ensure unrelated domains can advance concurrently with one shared pool.
    auto parallel=std::async(std::launch::async,[]{compare(56,19,65);});
    compare(80,28,96);
    parallel.get();
#else
    compare(80,28,96);
#endif
    constexpr int nx=30,ny=14,nz=26;
    FlowBox box(nx,ny,nz,.25);
    const V wind{5.,0.,0.};const double dt=1./60.;
    box.reset(wind);
    auto a=box.advance(wind,1.2,dt);
    require(a.after==0.&&a.faces==0&&a.force==V{}&&box.velocity({0.,1.,0.})==wind,"empty domain");
    std::vector<unsigned char> mask(nx*ny*nz);
    for(int k=9;k<=16;k++)for(int j=0;j<6;j++)for(int i=13;i<=16;i++)
        mask[(k*ny+j)*nx+i]=1;
    box.mask(mask);box.reset({});
    a=box.advance({},1.2,dt);
    require(a.solids==192&&a.faces==176&&a.force==V{}&&box.blocked({0.,1.,0.}),"box surface");
    box.reset(wind);
    auto first=box.advance(wind,1.2,dt,{},42);
    std::cout<<"divergence "<<first.before<<" to "<<first.after<<"\n";
    require(first.after<first.before*.05&&box.wallLeak()==0.,"projection");
    for(int n=0;n<150;++n)a=box.advance(wind,1.2,dt);
    const auto behind=box.velocity({1.,.75,0.});
    require(box.disturbance({1.,.75,0.},.75)==behind-wind&&box.disturbance({0.,.75,0.},.75)==V{}&&
            box.disturbance({10.,1.,0.},.75)==V{},"interior or exterior disturbance");
    const V rim{nx*.125-.375,.75,0.};
    require(box.disturbance(rim,.75)==(box.velocity(rim)-wind)*.5,"edge weight");
    require(box.disturbance({nx*.125,.75,0.},.75)==V{},"edge transition");
    std::cout<<"force "<<a.force.x<<" "<<a.force.y<<" "<<a.force.z<<" wake "<<behind.x<<" peak "<<a.peak
             <<" pressure "<<a.minPa<<" .. "<<a.maxPa<<" Pa, divergence "<<a.after<<"\n";
    require(a.force.x>0.&&std::abs(a.force.z)<.03*a.force.x&&behind.x<4.&&a.after<.08&&box.wallLeak()==0.,"symmetry and wake");
    auto copy=box;
    auto low=copy.advance(wind,.6,dt);
    auto high=box.advance(wind,1.2,dt);
    require(high.force.x==2.*low.force.x&&box.velocity({-2.,.5,0.})==copy.velocity({-2.,.5,0.}),"density scaling");
    box.reset({-5.,0.,0.});
    box.advance({-5.,0.,0.},1.2,dt,{},42);
    for(int n=0;n<150;++n)a=box.advance({-5.,0.,0.},1.2,dt);
    require(a.force.x<0.&&std::abs(a.force.x+high.force.x)<.06*high.force.x,"reverse load");
    auto transient=box;
    transient.reset({25.,0.,-12.});
    require(transient.condition(140)<.02&&transient.wallLeak()==0.&&
            transient.pressure({-1.,.25,0.})==0.,"constraint impulse retained");
    double highCfl=0.;int stages=0;
    for(int i=0;i<48;i++){
        auto next=transient.advance({25.,0.,-12.},1.2,1./60.,{},24);
        highCfl=std::max(highCfl,next.maxCourant);stages=std::max(stages,next.substeps);
        require(next.iterations==24*next.substeps&&next.maxCourant<=.940001&&transient.wallLeak()==0.&&next.peak<80.,"CFL control");
    }
    require(stages>=2&&highCfl>.3,"strong wind did not subdivide");
    std::cout<<"crossflow peak Courant "<<highCfl<<", max substeps "<<stages<<'\n';
    auto steady=[&](int rate){
        auto f=box;f.reset(wind);f.condition();double sum=0.;
        for(int n=0;n<rate*3;++n){
            auto frame=f.advance(wind,1.2,1./rate);
            if(n>=rate*2)sum+=frame.force.x/rate;
        }
        return sum;
    };
    double standard=steady(60),fine=steady(120);
    std::cout<<"steady obstacle force N at 60/120 "<<standard<<' '<<fine<<'\n';
    require(fine>0.&&std::abs(standard-fine)<.02*fine,"step dependent boundary");
    const auto original=box.velocity({-1.,.75,.25});
    auto fineBox=box.resampled(true);
    require(fineBox.solidCount()==8*box.solidCount()&&fineBox.wallLeak()==0.&&
            fineBox.count(0)==2*nx&&fineBox.spacing()==.125,"nested mask");
    require(std::abs(box.divergenceRms()-fineBox.divergenceRms())<2.e-6,"face prolongation divergence");
    auto restored=fineBox.resampled(false);
    for(int k=0;k<nz;++k)for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
        auto pos=box.point(i,j,k);
        require(restored.blocked(pos)==box.blocked(pos)&&restored.velocity(pos)==box.velocity(pos)&&
                restored.pressure(pos)==box.pressure(pos),"round trip lost state");
    }
    require(restored.velocity({-1.,.75,.25})==original,"probe transfer");
    const double transferredDiv=fineBox.divergenceRms();
    fineBox.advance({-5.,0.,0.},1.2,1./120.);
    auto merged=fineBox.resampled(false);
    require(merged.wallLeak()==0.&&merged.divergenceRms()<fineBox.divergenceRms()+2.e-6,"face restriction");
    std::cout<<"PASS nested grid transfer, divergence "<<box.divergenceRms()<<" -> "<<transferredDiv<<" after step "<<fineBox.divergenceRms()<<" restricted "<<merged.divergenceRms()<<'\n';
    int rejected=0;
    auto ragged=mask;ragged[0]=0;ragged[(9*ny+1)*nx+13]=0;
    auto irregular=box;irregular.mask(ragged);
    try{auto changed=irregular.resampled(false);(void)changed;}catch(const std::invalid_argument&){rejected++;}
    try{box.advance(wind,0.,dt);}catch(const std::invalid_argument&){rejected++;}
    try{box.velocity({0.,-1.,0.});}catch(const std::out_of_range&){rejected++;}
    try{mask[0]=1;box.mask(mask);}catch(const std::invalid_argument&){rejected++;}
    try{box.condition(0);}catch(const std::invalid_argument&){rejected++;}
    require(rejected==5&&box.blocked({0.,1.,0.}),"invalid input");
    std::cout<<"PASS steady uniform flow, sealed walls, pressure projection, wake, density, reversal, invalid parameters\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
