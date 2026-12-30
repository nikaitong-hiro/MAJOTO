#include "Physics/FlowBox.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace ge::physics;
using namespace ge::math;
namespace {
constexpr int X=32,Y=18,Z=24;
constexpr double h=.25;
void require(bool v,const char* label){if(!v)throw std::runtime_error(label);}
template<class F>void rejects(F f){try{f();}catch(const std::invalid_argument&){return;}require(false,"bad input");}
int id(int i,int j,int k){return (k*Y+j)*X+i;}
auto block(int left){
    std::vector<unsigned char> m(X*Y*Z);
    for(int i=left;i<left+5;i++)for(int j=4;j<11;j++)for(int k=8;k<16;k++)m[id(i,j,k)]=1;
    return m;
}
void uniform(FlowBox::Execution mode){
    FlowBox grid(X,Y,Z,h,mode);
    Vec3 inlet{4.,0.,-3.};
    grid.mask(block(11));grid.reset(inlet);
    FlowBox::Skin wall{};wall.boundary.linear=inlet;
    auto cold=grid;
    cold.condition(80,wall.boundary);
    const auto old=cold.advance(inlet,1.2,.008,{},60,wall);
    wall.boundary.extendVelocity=true;
    grid.condition(80,wall.boundary);
    auto r=grid.advance(inlet,1.2,.008,{},60,wall);
    std::cout<<"Uniform startup old="<<length(old.force)<<" corrected="<<length(r.force)<<" div "<<r.after<<" leak "<<grid.wallLeak()<<"\n";
    require(length(r.force)<1.e-6&&grid.wallLeak()==0.,"co-moving initial");
    for(int i:{12,13,12,11,10,11}){
        auto t=grid.remap(block(i),48);
        require(t.exposed==56&&t.covered==56&&t.opened==(7*8+8*8+7*9)&&t.interpolated==56,"face count");
        require(t.before<1.e-6&&t.after<1.e-6&&grid.wallLeak()==0.,"spurious flux");
        r=grid.advance(inlet,1.2,.008,{},36,wall);
        require(length(r.force)<1.e-6&&length(r.moment)<1.e-6&&r.after<1.e-6,"uniform acceleration");
    }
}
void overlap(FlowBox::Execution mode){
    auto a=block(11),b=block(12);
    FlowBox grid(X,Y,Z,h,mode);grid.mask(a);
    Vec3 wind{9.,0.,2.};grid.reset(wind);grid.condition(140);
    FlowBox::Skin skin{};skin.boundary={{0.,.12,0.},{.04,-.2,.03},{0.,1.5,0.}};
    for(int i=0;i<9;i++)grid.advance(wind,1.2,.008,{},32,skin);
    const auto initial=grid;
    auto bad=b;bad[id(0,1,1)]=1;
    rejects([&]{grid.remap(bad);});rejects([&]{grid.remap(a,0);});rejects([&]{grid.remap({},40);});
    auto unchanged=grid.remap(a);
    require(!unchanged.sweeps&&!unchanged.covered&&!unchanged.exposed,"same mask");
    auto ctrl=initial;
    auto x=ctrl.advance(wind,1.2,.008,{},32,skin),y=grid.advance(wind,1.2,.008,{},32,skin);
    require(length(x.force-y.force)==0&&x.after==y.after,"no-op exact");
    auto t=grid.remap(b,120);
    require(t.before>0.&&t.after<t.before*.01&&grid.wallLeak()==0.,"excess divergence");
    double peak=0.;int common=0;
    for(int i=0;i<X;i++)for(int j=0;j<Y;j++)for(int k=0;k<Z;k++){
        auto p=grid.point(i,j,k);
        if(b[id(i,j,k)])require(grid.pressure(p)==0.,"solid pressure");
        else if(!a[id(i,j,k)]){
            require(grid.pressure(p)==ctrl.pressure(p),"preserve pressure");
            ++common;peak=std::max(peak,std::abs(grid.pressure(p)));
        }
    }
    require(peak>1.&&common==t.preserved,"history count");
    const auto next=grid.advance(wind,1.2,.004,{},48,skin);
    require(std::isfinite(length(next.force))&&grid.wallLeak()==0.&&next.after<next.before,"full projection");
    auto missing=b;
    for(int j=0;j<10;j++)missing[id(17,j,13)]=1;
    grid.remap(missing);
    auto floor=grid.remap(b);
    require(floor.exposed==10&&grid.wallLeak()==0.,"floor release");
    std::cout<<"PASS vectorized="<<grid.vectorized()<<" common="<<common<<" released="<<t.exposed
        <<" delta div "<<t.before<<" -> "<<t.after<<" peak Pa "<<peak<<'\n';
}
}
// Compare the incremental path against a separate full rebuild over a
// sequence of sparse, dense, duplicate and floor-adjacent occupancy edits.
void localTopology(){
    constexpr int nx=23,ny=12,nz=17,n=nx*ny*nz;
    auto at=[](int i,int j,int k){return (k*ny+j)*nx+i;};
    auto compare=[](const FlowBox& a,const FlowBox& b){
        require(a.solidCount()==b.solidCount()&&a.wallCount()==b.wallCount()&&a.wallLeak()==b.wallLeak(),"wall support");
        for(int i=0;i<a.wallCount();++i){
            auto u=a.wall(i),v=b.wall(i);
            require(u.centre==v.centre&&u.normal==v.normal&&a.normalVelocity(i)==b.normalVelocity(i),"ordered face");
        }
        for(int k=0;k<nz;k++)for(int j=0;j<ny;j++)for(int i=0;i<nx;i++){
            auto p=a.point(i,j,k);
            require(a.blocked(p)==b.blocked(p)&&a.velocity(p)==b.velocity(p)&&a.pressure(p)==b.pressure(p),"field comparison");
        }
    };
    FlowBox a(nx,ny,nz,.17),b(nx,ny,nz,.17,FlowBox::Execution::serial);
    std::vector<unsigned char> body(n);
    auto lab=std::make_shared<FlowBox::Parts>();
    lab->owner.resize(n);lab->rates[1].offset={.33,.08,-.2};
    lab->rates[2].z={.01,.03,-.02};lab->rates[2].offset={-.08,.06,.19};
    for(int q=0;q<n;++q)lab->owner[q]=static_cast<unsigned char>(q%3);
    FlowBox::Skin moving{};moving.mu=1.79e-5;
    moving.boundary={{.05,.01,.03},{.04,.02,-.03},{.1,.5,.1},true,lab};
    Vec3 wind{2.,0.,.7};
    for(int j=0;j<4;++j)for(int k=5;k<=11;++k)for(int i=8;i<=13;++i)body[at(i,j,k)]=255;
    for(auto* g:{&a,&b}){g->mask(body);g->reset(wind);g->condition(48,moving.boundary);}
    unsigned state=68;
    auto rnd=[&](int max){state=1664525u*state+1013904223u;return int((state>>8)%unsigned(max));};
    int sparse=0,full=0,noop=0;
    for(int frame=0;frame<72;++frame){
        auto old=body;
        if(frame==0)body[at(1,0,1)]=1;
        else if(frame==1)body[at(nx-2,ny-2,nz-2)]=3;
        else if(frame==2){
            auto bad=std::make_shared<FlowBox::Parts>(*lab);
            bad->rates[7].offset={0.,0.,101.};
            bad->owner[at(11,1,7)]=7;
            auto change=body;change[at(5,1,4)]=8;
            rejects([&]{a.remap(change,16,bad);});
            compare(a,b);
            rejects([&]{a.remap(body,16,bad);});
            compare(a,b);
        }else if(frame==20||frame==21){
            for(int k=3;k<14;++k)for(int j=0;j<4;++j)for(int i=2;i<7;++i)body[at(i,j,k)]^=1;
        }else if(frame==30){
            // A fluid voxel can lose its last neighbour without itself changing.
            for(int off:{-1,1,-nx,nx,-nx*ny,nx*ny})body[at(11,7,6)+off]=1;
            body[at(11,7,6)]=0;
        }else if(frame==31)body[at(11,7,6)+nx]=0;
        else if(frame%8)for(int i=0;i<frame%15+1;++i){
            auto& value=body[at(1+rnd(nx-2),rnd(ny-1),1+rnd(nz-2))];
            value=value?0:2;
        }
        std::vector<unsigned char> marked(n);
        int changed=0;
        for(int i=0;i<n;++i)if(bool(body[i])!=bool(old[i])){
            ++changed;
            for(int d:{0,-1,1,nx,-nx*ny,nx*ny})marked[i+d]=1;
            if(i/nx%ny)marked[i-nx]=1;
        }
        auto u=a.remap(body,16,lab),v=b.remap(body,16,lab);
        require(u.covered==v.covered&&u.exposed==v.exposed&&u.opened==v.opened&&
                u.interpolated==v.interpolated&&u.preserved==v.preserved&&u.before==v.before&&u.after==v.after,"transfer comparison");
        if(!changed){++noop;require(!u.rebuilt&&!u.local&&!u.sweeps,"no-op");}
        else if(changed>n/32){++full;require(!u.local&&u.rebuilt==n,"dense fallback");}
        else{++sparse;require(u.local&&u.rebuilt==std::count(marked.begin(),marked.end(),1),"exact neighbour set");}
        compare(a,b);
        moving.boundary.extendVelocity=frame%6!=3;
        auto x=a.advance(wind,1.19,.004,{},18,moving),y=b.advance(wind,1.19,.004,{},18,moving);
        require(x.force==y.force&&x.moment==y.moment&&x.before==y.before&&x.after==y.after,"load comparison");
        compare(a,b);
    }
    require(full==2&&noop>4&&sparse>50,"edit coverage");
    std::cout<<"PASS local topology vs full, 72 frames, sparse="<<sparse<<" dense="<<full<<" unchanged="<<noop<<" validation rollback and floor\n";
}
struct RefuseAfterWork:PressureSolver {
    unsigned calls{};
    bool solve(const Call& data)noexcept override{
        if(data.residual){data.residual->finish();data.residual->finish();++calls;}
        return false;
    }
    Status status()const override{return {};}
};
void retryReduction(){
    FlowBox a(X,Y,Z,h);a.mask(block(11));a.reset({6.,0.,1.});
    auto b=a;auto refuse=std::make_shared<RefuseAfterWork>();a.setPressureSolver(refuse);
    auto x=a.advance({6.,0.,1.},1.2,.01),y=b.advance({6.,0.,1.},1.2,.01);
    require(refuse->calls&&x.before>0&&x.before==y.before&&x.after==y.after&&x.force==y.force,"repeated reduction");
    std::cout<<"PASS CPU fallback after device reduction runs exactly once\n";
}
int main()try{
    localTopology();retryReduction();
    for(auto path:{FlowBox::Execution::serial,FlowBox::Execution::automatic}){uniform(path);overlap(path);}
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
