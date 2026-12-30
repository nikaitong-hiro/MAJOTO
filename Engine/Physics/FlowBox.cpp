#include "Physics/FlowBox.hpp"
#include "Physics/FlowPatch.hpp"
#include "Physics/WindBatch.hpp"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <atomic>
#include <optional>
#include <cstring>
#include <stdexcept>

#include "Physics/FlowBoxSimd.inl"

namespace ge::physics {
namespace {
// Do not read a clock in normal CPU-only physics. Timings follow the
// parent grid even if a fine region is moved or replaced.
struct FlowTimer {
    using Clock=std::chrono::steady_clock;
    bool enabled;
    Clock::time_point last;
    explicit FlowTimer(bool active):enabled(active),last(active?Clock::now():Clock::time_point{}){}
    void lap(double& into){
        if(!enabled)return;
        auto now=Clock::now();
        into+=std::chrono::duration<double,std::milli>(now-last).count();
        last=now;
    }
};
}
FlowBox::FlowBox(int nx,int ny,int nz,double spacing,Execution path):dim{nx,ny,nz},dx(spacing),execution(path){
    for(int n:dim)if(n<4||n>192)throw std::invalid_argument("flow extent");
    if(!(dx>=.01&&dx<=20.)||nx*ny*nz>2000000)throw std::invalid_argument("flow grid");
    stride={1,nx+2,(nx+2)*(ny+2)};
    const auto n=stride[2]*(nz+2);
    for(auto& axis:u)axis.resize(n);
    for(auto& axis:advected)axis.resize(n);
    p.resize(n);rhs.resize(n);inv.resize(n);
    solid.resize(n);closed.resize(n);
#if defined(MAJOTO_FLOW_AVX)
    static const bool available=flowAvx();
    if(execution==Execution::automatic&&available&&nx%8==0)packed.resize(6*((nx+15)/16*8+2)*(ny+2)*(nz+2));
#endif
    mask(std::vector<unsigned char>(nx*ny*nz));
}
void FlowBox::mapLayers(void* state,void(*job)(void*,int,int)noexcept)const{
    slices(dim[2],vectorized()&&dim[0]*dim[1]*dim[2]>=65536,
           [=](int lo,int stop){job(state,lo,stop);});
}
FlowBox::Face FlowBox::checked(V v){
    if(!(math::dot(v,v)<=10000.))throw std::invalid_argument("flow velocity");
    return {float(v.x),float(v.y),float(v.z)};
}
int FlowBox::number(V pointHere)const{
    const int q=address(pointHere);
    return ((q/stride[2]-1)*dim[1]+(q%stride[2])/stride[1]-1)*dim[0]+q%stride[1]-1;
}
bool FlowBox::contains(V a)const{
    a=a-centre;
    return a.x>=-.5*dim[0]*dx&&a.x<.5*dim[0]*dx&&a.y>=0.&&a.y<dim[1]*dx&&
           a.z>=-.5*dim[2]*dx&&a.z<.5*dim[2]*dx;
}
int FlowBox::address(V a)const{
    if(!contains(a))throw std::out_of_range("flow sample");
    a=a-centre;
    return cell(std::clamp(int(a.x/dx+.5*dim[0]),0,dim[0]-1),std::min(int(a.y/dx),dim[1]-1),
                std::clamp(int(a.z/dx+.5*dim[2]),0,dim[2]-1));
}
bool FlowBox::blocked(V a)const{return solid[address(a)]!=0;}
double FlowBox::pressure(V a)const{return pa*p[address(a)];}
float FlowBox::interpolate(float x,float y,float z,int a)const{
    x=std::clamp(x,-.999f,float(dim[0])-.001f);
    y=std::clamp(y,0.f,float(dim[1])-.001f);
    z=std::clamp(z,-.999f,float(dim[2])-.001f);
    const int i=int(std::floor(x)),j=int(y),k=int(std::floor(z));
    x-=float(i);y-=float(j);z-=float(k);
    auto row=[&](int q){return (1.f-x)*u[a][q]+x*u[a][q+1];};
    auto plane=[&](int q){return (1.f-y)*row(q)+y*row(q+stride[1]);};
    const int id=cell(i,j,k);
    return (1.f-z)*plane(id)+z*plane(id+stride[2]);
}
FlowBox::V FlowBox::velocity(V a)const{
    if(blocked(a))return {};
    a=a-centre;
    float x=float(a.x/dx+.5*dim[0]-.5),y=float(a.y/dx-.5),z=float(a.z/dx+.5*dim[2]-.5);
    return {interpolate(x+.5f,y,z,0),interpolate(x,y+.5f,z,1),interpolate(x,y,z+.5f,2)};
}
FlowBox::V FlowBox::disturbance(V a,double blendMetres)const{
    if(!(blendMetres>0.)||!std::isfinite(blendMetres))throw std::invalid_argument("flow blend width");
    if(!lastDt||!contains(a)||blocked(a))return {};
    const auto local=a-centre;
    const double margin=std::min({.5*dim[0]*dx-std::abs(local.x),.5*dim[2]*dx-std::abs(local.z),dim[1]*dx-local.y});
    const double t=std::clamp(margin/blendMetres,0.,1.);
    const auto ambient=checked(lastWind);
    const auto delta=velocity(a)-V{ambient[0],ambient[1],ambient[2]};
    return delta*(t*t*(3.-2.*t));
}
void FlowBox::mask(std::span<const unsigned char> body){
    const auto [nx,ny,nz]=dim;
    if(body.size()!=size_t(nx*ny*nz))throw std::invalid_argument("flow mask size");
    for(int k=0;k<nz;k++)for(int j=0;j<ny;j++)for(int i=0;i<nx;i++)
        if(body[(k*ny+j)*nx+i]&&(!i||i==nx-1||j==ny-1||!k||k==nz-1))
            throw std::invalid_argument("flow mask touches open boundary");
    prescribed=false;wallMotion={};lastDt=0.;
    std::fill(inv.begin(),inv.end(),0.f);
    obstacles=0;faces.clear();donors.clear();for(auto& list:parity)list.clear();
    std::fill(p.begin(),p.end(),0.f);std::fill(closed.begin(),closed.end(),static_cast<unsigned char>(0));
    for(int k=0;k<nz;k++)for(int i=0;i<nx;i++)solid[cell(i,-1,k)]=1;
    for(int k=0;k<nz;k++)for(int j=0;j<ny;j++)for(int i=0;i<nx;i++){
        const int q=cell(i,j,k);
        solid[q]=body[(k*ny+j)*nx+i]!=0;
        obstacles+=solid[q];
    }
    for(int k=0;k<nz;k++)for(int j=0;j<ny;j++)for(int i=0;i<nx;i++){
        const int q=cell(i,j,k);
        const int local=(k*ny+j)*nx+i,step[]={1,nx,nx*ny};
        int degree=6,bits=0;
        for(int a=0;a<3;a++){
            if(solid[q]||solid[q-stride[a]]){
                closed[q]|=static_cast<unsigned char>(1<<a);u[a][q]=0.f;
            }
            if(solid[q]){
                if(solid[q-stride[a]]&&(a!=1||j>0))bits|=1<<a;
                continue;
            }
            for(int sign:{-1,1})if(solid[q+sign*stride[a]]){
                --degree;
                if(!(a==1&&j==0&&sign==-1))faces.push_back({q,a,sign,point(i,j,k),0.f,local+sign*step[a]});
            }
        }
        if(solid[q])donors.push_back({point(i,j,k),q,local,bits});
        else if(degree){
            inv[q]=1.f/float(degree);
            parity[(i+j+k)&1].push_back(q);
        }
    }
}
void FlowBox::reset(V velocity){
    const auto f=checked(velocity);lastDt=0.;lastWind=velocity;
    if(prescribed)for(auto& w:faces)w.target=0.f;
    prescribed=false;wallMotion={};
    std::fill(p.begin(),p.end(),0.f);
    for(size_t q=0;q<u[0].size();q++)for(int a=0;a<3;a++)u[a][q]=(closed[q]&(1<<a))?0.f:f[a];
}
double FlowBox::normalVelocity(int index)const{
    const auto& w=faces.at(size_t(index));
    return w.sign*double(u[w.axis][slot(w)]);
}
FlowBox::V FlowBox::movingAt(const Boundary& motion,V cellCentre,int axis,double direction)const{
    auto v=motion.at(cellCentre);
    if(!motion.parts)return v;
    // +/-1: cellCentre belongs to the neighbouring gas cell. 0: cellCentre is
    // the solid on the high side of an internal MAC face.
    const V step{axis==0?dx:0.,axis==1?dx:0.,axis==2?dx:0.};
    const V solidPoint=cellCentre+step*direction-centre;
    const int i=int(solidPoint.x/dx+.5*dim[0]),j=int(solidPoint.y/dx),k=int(solidPoint.z/dx+.5*dim[2]);
    const auto& field=*motion.parts;
    auto id=field.owner.at((k*dim[1]+j)*dim[0]+i);
    return v+field.rates[id].at(cellCentre+step*(direction==0.?-.5:direction*.5));
}
// Compute and validate all velocities before publishing any of them. The
// owner is the exact mask index of the solid, not a rounded sample in space.
// An owner may change while occupancy stays constant, so never cache a rate.
void FlowBox::prepareWall(const Boundary& motion,const std::vector<Wall>& walls,
                          const std::vector<Interior>& inside,bool checkAll){
    const auto* labels=motion.parts.get();
    if(labels&&labels->owner.size()!=size_t(dim[0]*dim[1]*dim[2]))throw std::invalid_argument("wall labels");
    const auto l=motion.linear,r=motion.angular,c=motion.pivot;
    if(!(math::dot(c,c)<1.e12&&math::dot(r,r)<=1.e6))throw std::invalid_argument("invalid wall motion");
    checked(l);
    const bool moving=labels||math::dot(l,l)>0.||math::dot(r,r)>0.;
    targets.moving=moving;
    if(!moving)return;
    const V axis[]={{dx,0.,0.},{0.,dx,0.},{0.,0.,dx}};
    auto evaluate=[&](size_t n,auto job){
        // Worker tasks must not throw. A failed range is reported on the
        // calling thread only after all other ranges have joined.
        std::atomic<bool> failed{false};
        slices(int(n),vectorized()&&n>=8192,[&](int begin,int end){
            for(int i=begin;i<end;i++)if(!job(i)){failed.store(true,std::memory_order_relaxed);return;}
        });
        if(failed.load(std::memory_order_relaxed))throw std::invalid_argument("flow velocity");
    };
    targets.normal.resize(walls.size());
    evaluate(walls.size(),[&](int i){
        const auto& w=walls[i];
        auto v=motion.at(w.arm);
        if(labels)v=v+labels->rates[labels->owner[w.owner]].at(w.arm+axis[w.axis]*(w.sign*.5));
        if(!(math::dot(v,v)<=10000.))return false;
        targets.normal[i]=float(w.axis==0?v.x:w.axis==1?v.y:v.z);
        return true;
    });
    if(!motion.extendVelocity)return;
    targets.internal.resize(inside.size());
    evaluate(inside.size(),[&](int i){
        const auto& d=inside[i];
        if(!d.bits&&!checkAll)return true;
        const auto rigid=motion.at(d.at);
        if(!labels){
            if(!(math::dot(rigid,rigid)<=10000.))return false;
            targets.internal[i]={float(rigid.x),float(rigid.y),float(rigid.z)};
        }else{
            const auto& rate=labels->rates[labels->owner[d.owner]];
            for(int a=0;a<3;a++)if(checkAll||(d.bits&(1<<a))){
                auto v=rigid+rate.at(d.at+axis[a]*(-.5));
                if(!(math::dot(v,v)<=10000.))return false;
                targets.internal[i][a]=float(a==0?v.x:a==1?v.y:v.z);
            }
        }
        return true;
    });
}
void FlowBox::commitWall(const Boundary& motion,Report& stats){
    const bool moving=targets.moving;
    const bool extend=moving&&motion.extendVelocity;
    if(motion.extendVelocity||wallMotion.extendVelocity){
        slices(int(donors.size()),vectorized()&&donors.size()>=8192,[&](int first,int end){
            for(int i=first;i<end;++i){
                const auto& d=donors[i];
                for(int a=0;a<3;a++)if(d.bits&(1<<a))
                    u[a][d.index]=extend?targets.internal[i][a]:0.f;
            }
        });
    }
    for(size_t i=0;i<faces.size();i++){
        auto& w=faces[i];
        w.target=moving?targets.normal[i]:0.f;
        u[w.axis][slot(w)]=w.target;
        stats.normalFaces+=w.target!=0.f;
        stats.normalPeak=std::max(stats.normalPeak,std::abs(double(w.target)));
    }
    prescribed=moving;wallMotion=motion;
}
void FlowBox::impose(Boundary motion,Report& stats){
    prepareWall(motion,faces,donors,false);
    if(!targets.moving&&!prescribed)return;
    commitWall(motion,stats);
}
double FlowBox::wallLeak()const{
    double peak=0.;
    if(prescribed){
        for(const auto& w:faces)
            peak=std::max(peak,std::abs(double(u[w.axis][slot(w)])-w.target));
        for(int k=0;k<dim[2];k++)for(int i=0;i<dim[0];i++)
            peak=std::max(peak,std::abs(double(u[1][cell(i,0,k)])));
        return peak;
    }
    for(size_t q=0;q<u[0].size();q++)for(int a=0;a<3;++a)
        if(closed[q]&(1<<a))peak=std::max(peak,std::abs(double(u[a][q])));
    return peak;
}
double FlowBox::divergenceRms()const{
    double sum=0.;
    for(const auto& list:parity)for(int q:list){
        const double d=(u[0][q+1]-u[0][q])+(u[1][q+stride[1]]-u[1][q])+(u[2][q+stride[2]]-u[2][q]);
        sum+=d*d;
    }
    return std::sqrt(sum/double(parity[0].size()+parity[1].size()))/dx;
}
// Exact 2:1 transfer for the same domain and piecewise-constant obstacle.
// Split a parent face into four children with the same normal speed.
// The midpoint face takes the two-parent average so each of the eight
// child cells inherits its parent's discrete divergence.
FlowBox FlowBox::resampled(bool finer)const{
    if(prescribed)throw std::invalid_argument("rest the moving boundary before resampling");
    const auto [nx,ny,nz]=dim;
    if(!finer&&((nx|ny|nz)&1))throw std::invalid_argument("odd flow extent");
    auto scale=[&](int n){return finer?2*n:n/2;};
    const int X=scale(nx),Y=scale(ny),Z=scale(nz);
    FlowBox out(X,Y,Z,finer?.5*dx:2.*dx,execution);
    out.solver=solver;
    out.centre=centre;
    std::vector<unsigned char> body;body.reserve(size_t(X)*Y*Z);
    for(int k=0;k<Z;k++)for(int j=0;j<Y;j++)for(int i=0;i<X;i++){
        int src=finer?cell(i/2,j/2,k/2):cell(i*2,j*2,k*2);
        if(!finer)for(int z=0;z<2;z++)for(int y=0;y<2;y++)for(int x=0;x<2;x++){
            if(solid[src+x+y*stride[1]+z*stride[2]]!=solid[src])
                throw std::invalid_argument("coarsening would change obstacle");
        }
        body.push_back(solid[src]);
    }
    out.mask(body);
    out.reset(lastWind);
    out.pa=pa*(finer?.5:2.);
    out.lastDt=lastDt;
    for(int k=0;k<Z;k++)for(int j=0;j<Y;j++)for(int i=0;i<X;i++){
        const int q=out.cell(i,j,k),src=finer?cell(i/2,j/2,k/2):cell(i*2,j*2,k*2);
        if(finer)out.p[q]=2.f*p[src];
        else{
            double sum=0.;
            for(int z=0;z<2;z++)for(int y=0;y<2;y++)for(int x=0;x<2;x++)
                sum+=p[src+x+y*stride[1]+z*stride[2]];
            out.p[q]=float(sum/16.);
        }
        const int pos[]{i,j,k};
        for(int a=0;a<3;a++){
            const int s=stride[a],t=out.stride[a],v=stride[(a+1)%3],w=stride[(a+2)%3];
            auto average=[&](int f){
                return float(.25*(double(u[a][f])+u[a][f+v]+u[a][f+w]+u[a][f+v+w]));
            };
            if(!(out.closed[q]&(1<<a))){
                out.u[a][q]=finer?((pos[a]&1)?.5f*(u[a][src]+u[a][src+s]):u[a][src]):average(src);
            }
            if(pos[a]==out.dim[a]-1)out.u[a][q+t]=finer?u[a][src+s]:average(src+2*s);
        }
    }
    return out;
}

// Unsplit donor-cell transport on MAC faces. Compute the spatial derivative
// first. The time increment is bounded by the largest local sum of outgoing
// characteristic speeds, including edges of the obstacle.
double FlowBox::tendencies(const Face& wind,double relaxation){
    const auto [nx,ny,nz]=dim;
    const float edge=float(relaxation*dx);
    std::array<float,192> limits{};
    slices(nz,vectorized()&&nx*ny*nz>=65536,[&](int lo,int stop){
#if defined(MAJOTO_FLOW_AVX)
        if(vectorized()){
            limits[lo]=transportSlab(u,advected,closed.data(),wind.data(),edge,nx,ny,nz,lo,stop);
            return;
        }
#endif
        float limit=edge;
        for(int k=lo;k<stop;k++)for(int j=0;j<ny;j++)for(int i=0,q=cell(0,j,k);i<nx;i++,q++){
            const int pos[]{i,j,k};
            for(int a=0;a<3;a++){
                const int r=q-stride[a];
                if(pos[a]==dim[a]-1){
                    const int hi=q+stride[a];
                    advected[a][hi]=edge*(wind[a]-u[a][hi]);
                }
                if(closed[q]&(1<<a)){advected[a][q]=0.f;continue;}
                float own=u[a][q];
                if(!pos[a]){advected[a][q]=edge*(wind[a]-own);continue;}
                float delta=0.f,speed=0.f;
                for(int b=0;b<3;b++){
                    const int s=stride[b];
                    // Each side of this staggered control volume shares one
                    // carrier speed with the neighbouring volume. Use the
                    // incoming contributions in velocity-difference form.
                    const float left=std::max(0.f,.5f*(u[b][r]+u[b][q]));
                    const float right=std::max(0.f,-.5f*(u[b][r+s]+u[b][q+s]));
                    speed+=left+right;
                    delta+=left*(u[a][q-s]-own)+right*(u[a][q+s]-own);
                }
                limit=std::max(limit,speed);
                advected[a][q]=delta;
            }
        }
        limits[lo]=limit;
    });
    return double(*std::max_element(limits.begin(),limits.begin()+nz))/dx;
}

double FlowBox::condition(int iterations){return condition(iterations,{});}
double FlowBox::condition(int iterations,Boundary motion){
    if(iterations<1||iterations>200)throw std::invalid_argument("flow conditioning sweeps");
    Report bounds{};impose(motion,bounds);
    std::fill(p.begin(),p.end(),0.f);lastDt=0.;
    auto stats=project(1.,1.,{},iterations);
    // This correction is a constraint impulse, not a sustained pressure.
    std::fill(p.begin(),p.end(),0.f);lastDt=0.;
    return stats.after;
}

#include "MovingGrid.inl"
#include "WallStress.inl"
FlowBox::Report FlowBox::advance(V inlet,double rho,double dt,V about,int iterations){
    return advance(inlet,rho,dt,about,iterations,{});
}
FlowBox::Report FlowBox::advance(V inlet,double rho,double dt,V about,int iterations,Skin skin){
    return advanceImpl(inlet,rho,dt,about,iterations,skin,nullptr);
}
FlowBox::Report FlowBox::advanceImpl(V inlet,double rho,double dt,V about,int iterations,Skin skin,Peer* peer){
    if(!((skin.mu==0.&&skin.velocity.empty())||(skin.mu>=1.e-9&&skin.mu<=1.&&rho>=1.e-6))||
       (!skin.velocity.empty()&&skin.velocity.size()!=faces.size()))
        throw std::invalid_argument("flow wall data");
    auto overlap=[](std::span<const V> x,std::span<const V> y){
        if(x.empty()||y.empty())return false;
        const auto a=reinterpret_cast<std::uintptr_t>(x.data()),b=reinterpret_cast<std::uintptr_t>(y.data());
        return a>b?a-b<y.size_bytes():b-a<x.size_bytes();
    };
    for(auto out:{skin.faceForce,skin.facePressure}){
        if(!out.empty()&&out.size()!=faces.size())throw std::invalid_argument("wall output size");
        if(overlap(skin.velocity,out))throw std::invalid_argument("wall output overlaps input");
    }
    if(overlap(skin.faceForce,skin.facePressure))throw std::invalid_argument("wall outputs overlap");
    for(auto v:skin.velocity)checked(v);
    const auto ambient=checked(inlet);
    const double speed=math::length(inlet);
    if(!(dt>=1.e-8&&dt<=.05&&rho>0.&&rho<=10.&&iterations>=1&&iterations<=200&&
        math::dot(about,about)<1.e12&&speed*dt<=4.*dx))
        throw std::invalid_argument("invalid flow step");
    // The outer normal speed belongs to a single layer of faces. Exchange
    // it over a cell crossing time. Holding a fixed relaxation time when
    // the grid is refined would reduce the impulse per unit surface area.
    auto& destination=peer?peer->outer:*this;
    FlowTimer imposeTimer(bool(destination.solver));
    Report out{};impose(skin.boundary,out);
    imposeTimer.lap(destination.cost.wall);
    std::fill(skin.facePressure.begin(),skin.facePressure.end(),V{});
    lastWind=inlet;
    const double relaxation=std::max(.5,speed)/dx;
    if(destination.solver&&destination.solver->windEnabled()&&
       residentStep(out,peer,skin,rho,dt,about,iterations,ambient,relaxation))return out;
    std::vector<V> sum(skin.faceForce.size());
    double left=dt;
    while(left>dt*1.e-10){
        if(out.substeps>=64)throw std::runtime_error("flow substep budget");
        auto& owner=peer?peer->outer:*this;
        auto& timing=owner.cost;
        FlowTimer timer(bool(owner.solver));
        if(peer)peer->patch.halo(peer->outer);
        double rate=tendencies(ambient,peer?0.:relaxation);
        if(peer)rate=std::max(rate,peer->patch.coarseRate(peer->outer,ambient,relaxation*.5));
        timer.lap(timing.tendency);
        Report visc{};
        if(skin.mu>0.)rate+=traction(skin,rho,about,visc);
        const double span=left/std::max(1.,std::ceil(left*rate/.94));
        if(skin.mu>0.&&!sum.empty())for(size_t i=0;i<sum.size();i++)
            sum[i]=sum[i]+skin.faceForce[i]*(span/dt);
        timer.lap(timing.traction);
        if(peer)peer->outer.transport(span,ambient);
        transport(span,ambient);
        timer.lap(timing.transport);
        const auto a=project(span,rho,about,iterations,nullptr,skin.facePressure,span/dt,peer);
        blend(out,a,visc,span/dt,iterations,span*rate);
        left-=span;
    }
    std::copy(sum.begin(),sum.end(),skin.faceForce.begin());
    return out;
}

void FlowBox::transport(double span,const Face& ambient){
    const auto [nx,ny,nz]=dim;
    const float interval=float(span/dx);
    slices(nz,vectorized()&&nx*ny*nz>=65536,[&](int lo,int stop){
#if defined(MAJOTO_FLOW_AVX)
        if(vectorized()){
            advanceSlab<false>(u,advected,closed.data(),nullptr,interval,nx,ny,nz,lo,stop);
            return;
        }
#endif
        for(int k=lo;k<stop;k++)for(int j=0;j<ny;j++)for(int i=0,q=cell(0,j,k);i<nx;i++,q++){
            const int pos[]{i,j,k};
            for(int a=0;a<3;a++){
                u[a][q]+=interval*advected[a][q];
                if(pos[a]==dim[a]-1){
                    const int hi=q+stride[a];u[a][hi]+=interval*advected[a][hi];
                }
            }
        }
    });
    // Fill transverse halo samples with the free stream. Do not
    // overwrite open normal faces, which participate in projection.
    auto halo=[&](int q,int normal){
        for(int a=0;a<3;a++)if(a!=normal)u[a][q]=ambient[a];
    };
    for(int k=0;k<nz;k++)for(int j=0;j<ny;j++){
        for(int a=0;a<3;a++)u[a][cell(-1,j,k)]=ambient[a];
        halo(cell(nx,j,k),0);
    }
    for(int k=0;k<nz;k++)for(int i=0;i<nx;i++){
        for(int a=0;a<3;a++)u[a][cell(i,-1,k)]=a==1?0.f:u[a][cell(i,0,k)];
        halo(cell(i,ny,k),1);
    }
    for(int j=0;j<ny;j++)for(int i=0;i<nx;i++){
        for(int a=0;a<3;a++)u[a][cell(i,j,-1)]=ambient[a];
        halo(cell(i,j,nz),2);
    }
}
void FlowBox::relax(int iterations,const float* diagonal){
    const auto [nx,ny,nz]=dim;
    const int sy=stride[1],sz=stride[2];
    // Red-black SOR on the cell graph. The solid-neighbour coefficient
    // is omitted. Ghost cells on open boundaries carry zero gauge pressure.
#if defined(MAJOTO_FLOW_AVX)
    if(!packed.empty())solveColours(p.data(),rhs.data(),diagonal,packed.data(),nx,ny,nz,iterations);
    else
#endif
    for(int sweep=0;sweep<iterations;sweep++)for(const auto& set:parity)for(int q:set){
        const float sum=(p[q-1]+p[q+1])+(p[q-sy]+p[q+sy])+(p[q-sz]+p[q+sz]);
        const float target=(sum-rhs[q])*diagonal[q];
        p[q]+=1.72f*(target-p[q]);
    }
}
void FlowBox::correct(){
    const auto [nx,ny,nz]=dim;
    const int sy=stride[1],sz=stride[2];
    slices(nz,vectorized()&&nx*ny*nz>=65536,[&](int lo,int stop){
#if defined(MAJOTO_FLOW_AVX)
        if(vectorized()){
            advanceSlab<true>(u,advected,closed.data(),p.data(),0.f,nx,ny,nz,lo,stop);
            return;
        }
#endif
        for(int k=lo;k<stop;k++)for(int j=0;j<ny;j++)for(int i=0,q=cell(0,j,k);i<nx;i++,q++){
            for(int a=0;a<3;a++)if(!(closed[q]&(1<<a)))u[a][q]-=p[q]-p[q-stride[a]];
            if(i==nx-1)u[0][q+1]+=p[q];
            if(j==ny-1)u[1][q+sy]+=p[q];
            if(k==nz-1)u[2][q+sz]+=p[q];
        }
    });
}
#include "FlowPatch.inl"

void FlowBox::blend(Report& out,const Report& a,const Report& visc,double weight,int iterations,double courant){
    out.pressureW+=a.pressureW*weight;
    out.pressureForce=out.pressureForce+a.force*weight;
    out.pressureMoment=out.pressureMoment+a.moment*weight;
    out.shear=out.shear+visc.shear*weight;
    out.shearMoment=out.shearMoment+visc.shearMoment*weight;
    out.fluidShear=out.fluidShear+visc.fluidShear*weight;
    out.fluidShearMoment=out.fluidShearMoment+visc.fluidShearMoment*weight;
    out.dissipatedW+=visc.dissipatedW*weight;
    out.fluidW+=visc.fluidW*weight;out.surfaceW+=visc.surfaceW*weight;
    out.frictionPeakPa=std::max(out.frictionPeakPa,visc.frictionPeakPa);
    out.maxYplus=std::max(out.maxYplus,visc.maxYplus);
    out.movingFaces=visc.movingFaces;
    out.force=out.pressureForce+out.shear;
    out.moment=out.pressureMoment+out.shearMoment;
    out.solids=a.solids;out.faces=a.faces;out.iterations+=iterations;
    out.minPa=a.minPa;out.maxPa=a.maxPa;
    out.peak=std::max(out.peak,a.peak);
    out.before=a.before;out.after=a.after;
    out.maxCourant=std::max(out.maxCourant,courant);
    ++out.substeps;
}
void FlowBox::pressureLoads(Report& stats,V about,std::span<V> loads,double weight,double unit,std::span<const float> values)const{
    size_t faceIndex=0;
    for(const auto& w:faces){
        double value=(values.empty()?p[w.fluid]:values[faceIndex])*unit;
        stats.minPa=std::min(stats.minPa,value);stats.maxPa=std::max(stats.maxPa,value);
        double f=w.sign*value*dx*dx;
        const V force{w.axis==0?f:0.,w.axis==1?f:0.,w.axis==2?f:0.};
        if(!loads.empty()){
            auto& load=loads[faceIndex];
            load=load+force*weight;
        }
        ++faceIndex;
        stats.pressureW+=f*w.target;
        stats.force=stats.force+force;
        stats.moment=stats.moment+math::cross(w.arm-about,force);
    }
}
#include "FlowResident.inl"

FlowBox::Report FlowBox::project(double dt,double rho,V about,int iterations,const float* targetDivergence,std::span<V> loads,double weight,Peer* peer){
    Report stats{};
    stats.solids=obstacles;stats.faces=int(faces.size());stats.iterations=iterations;
    const auto [nx,ny,nz]=dim;
    const int sy=stride[1],sz=stride[2];
    auto& parent=peer?peer->outer:*this;
    auto& timing=parent.cost;
    FlowTimer timer(bool(parent.solver));
    if(parent.solver)++timing.projections;
    float scale=1.f;
    // p stores the velocity correction, proportional to the last step length.
    if(lastDt>0.&&lastDt!=dt){
        scale=float(dt/lastDt);
        for(float& value:p)value*=scale;
    }
    lastDt=dt;
    pa=rho*dx/dt;
    auto div=[&](int q){
        return (u[0][q+1]-u[0][q])+(u[1][q+sy]-u[1][q])+(u[2][q+sz]-u[2][q]);
    };
    // Keep the original summation order even with parallel velocity work.
    auto residual=[&](double& norm,bool peak){
        std::array<double,192> speeds{};
        slices(nz,vectorized()&&nx*ny*nz>=65536,[&](int lo,int stop){
            double limit=0.;
            for(int k=lo;k<stop;k++)for(int j=0;j<ny;j++)for(int i=0,q=cell(0,j,k);i<nx;i++,q++){
                rhs[q]=div(q);
                if(targetDivergence)rhs[q]-=targetDivergence[q];
                if(peak&&inv[q]!=0.f){
                    const Face f{u[0][q],u[1][q],u[2][q]};
                    limit=std::max(limit,double(f[0]*f[0]+f[1]*f[1]+f[2]*f[2]));
                }
            }
            speeds[lo]=limit;
        });
        if(peak)for(const auto& set:parity)for(int q:set)norm+=double(rhs[q])*rhs[q];
        return *std::max_element(speeds.begin(),speeds.begin()+nz);
    };
    residual(stats.before,false);
    timer.lap(timing.assemble);
    // Accumulate the pre-projection norms in the reference order while
    // the device works on the uploaded RHS. No reads of pressure here.
    const bool transient=targetDivergence!=nullptr;
    auto reduce=[&]()noexcept{
        independent(peer?2:1,vectorized()&&p.size()>=65536,[&](int job)noexcept{
            if(job==0){
                for(const auto& set:parity)for(int q:set)stats.before+=double(rhs[q])*rhs[q];
            }else{
                auto& patch=peer->patch;
                auto& c=peer->outer;
                double sum=0.;
                for(int q:patch.exterior){
                    const double r=transient?FlowPatch::divergence(c,q):c.rhs[q];
                    sum+=r*r;
                }
                patch.audit.exteriorBefore=std::sqrt(sum/patch.exterior.size())/c.dx;
            }
        });
    };
    PressureSolver::Reduction work(reduce);
    if(peer){
        peer->patch.solve(peer->outer,dt,rho,iterations,transient,scale,work);
        timer=FlowTimer(bool(parent.solver));
    }else{
        const bool done=solver&&solver->solve({level(inv,scale),{},{},iterations,transient,&work});
        work.finish();
        if(!done)relax(iterations,inv.data());
        timer.lap(timing.solve);
    }
    correct();
    timer.lap(timing.correct);
    if(peer){
        peer->patch.finish(peer->outer,transient);
        timer.lap(timing.seam);
    }
    const double speed2=residual(stats.after,true);
    timer.lap(timing.residual);
    const double n=double(parity[0].size()+parity[1].size());
    stats.before=std::sqrt(stats.before/n)/dx;
    stats.after=std::sqrt(stats.after/n)/dx;
    stats.peak=std::sqrt(speed2);
    pressureLoads(stats,about,loads,weight,pa);
    if(!std::isfinite(stats.after+stats.before+stats.peak+math::length(stats.force)))
        throw std::runtime_error("unstable flow state");
    timer.lap(timing.loads);
    return stats;
}
}
