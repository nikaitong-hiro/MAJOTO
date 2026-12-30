#include "Physics/FlowPatch.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace ge::physics;
using namespace ge::math;
namespace {
void require(bool v,const char* label){if(!v)throw std::runtime_error(label);}
template<class F>void rejects(F f){try{f();}catch(const std::invalid_argument&){return;}require(false,"bad input");}
using Mask=std::vector<unsigned char>;
Mask ball(const FlowBox& g,double x=0.){
    Mask m(g.count(0)*g.count(1)*g.count(2));int n=0;
    for(int k=0;k<g.count(2);++k)for(int j=0;j<g.count(1);++j)for(int i=0;i<g.count(0);++i){
        auto p=g.point(i,j,k);require(g.number(p)==n,"world index");
        auto r=p-Vec3{x,1.,0.};m[n++]=dot(r,r)<.25;
    }
    return m;
}
double run(FlowBox::Execution path){
    FlowBox c(24,12,24,.25,path),ref(48,24,48,.125,path);
    Vec3 wind{4.,0.,1.};c.reset(wind);
    FlowPatch p(c,{{4,0,4},{16,10,16}});
    const auto& f=p.child();
    auto body=ball(f);
    rejects([&]{FlowPatch bad(c,{{0,0,4},{16,10,16}});});
    rejects([&]{auto bad=body;bad[0]=1;p.seed(c,bad);});
    rejects([&]{FlowPatch::enclose(c,Mask(24*12*24));});
    p.seed(c,Mask(body.size()));p.condition(c,{},60);
    for(int i=0;i<4;++i){
        const auto step=p.advance(c,wind,1.2,.01,{},30,{});
        require(!step.after&&!step.maxPa&&!p.audit.mismatch&&!p.audit.exteriorAfter,"uniform flow");
    }
    c.reset(wind);p.seed(c,body);p.condition(c,{},192);
    ref.mask(ball(ref));ref.reset(wind);ref.condition(192);
    require(f.solidCount()==ref.solidCount()&&f.wallCount()==ref.wallCount()&&!c.solidCount(),"geometry");
    double work=0.,full=0.,maxFlux=0.;
    std::vector<Vec3> loads(f.wallCount());FlowBox::Skin walls{};walls.facePressure=loads;
    for(int i=0;i<20;++i){
        const auto a=p.advance(c,wind,1.2,.01,{},72,walls);
        const auto b=ref.advance(wind,1.2,.01,{},72);
        Vec3 sum{};for(auto v:loads)sum=sum+v;
        auto d=sum-a.force;
        require(dot(d,d)<1e-16&&!f.wallLeak()&&a.maxCourant<=.941,"load/flux");
        for(int l=0;l<p.audit.interfaces;++l){
            const auto s=p.sample(c,l);double err=s.parent;for(double v:s.children)err-=.25*v;
            maxFlux=std::max(maxFlux,std::abs(err));
        }
        work+=dot(a.force,wind)*.01;full+=dot(b.force,wind)*.01;
    }
    std::cout<<"patch J="<<work<<" global J="<<full<<" relative="<<std::abs(work/full-1.)
             <<" seam="<<maxFlux<<" exterior="<<p.audit.exteriorAfter<<" interior="<<f.divergenceRms()
             <<" cells="<<p.audit.active<<"/55296"<<std::endl;
    require(full>0.&&std::abs(work/full-1.)<.005&&maxFlux<1.e-6,"reference");
    require(p.audit.exteriorAfter<.001&&f.divergenceRms()<.001,"pressure convergence");
    const auto m=p.remap(c,ball(f,.125),100,{});
    require(m.exposed&&m.covered&&m.after<m.before&&!f.wallLeak()&&p.fluxError(c)<1.e-6,"remap");
    auto outer=ball(c,.125);auto region=FlowPatch::enclose(c,outer,3);
    FlowPatch next(c,region);next.seed(c,ball(next.child(),.125),&p);
    next.condition(c,{},120);
    auto test=next.advance(c,wind,1.2,.01,{},60,{});
    require(std::isfinite(test.force.x)&&!next.child().wallLeak()&&next.fluxError(c)<1.e-6,"resize");
    return work;
}
}
int main(){
    try{
        double s=run(FlowBox::Execution::serial),a=run(FlowBox::Execution::automatic);
        require(std::abs(s-a)<1e-4,"kernel difference");
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
