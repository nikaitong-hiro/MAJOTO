#include "GasVolume.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#ifdef _MSC_VER
#include <execution>
#endif

namespace ge::physics {
namespace {
using F=GasVolume;
using V=F::V;
using G=F::Gas;
using Q=F::Amount;
constexpr double gam=GasFlow::gamma, gm=gam-1.,cv=GasFlow::R/gm;
constexpr V basis[]={{1,0,0},{0,1,0},{0,0,1}};
double component(V v,int k){return k==0?v.x:k==1?v.y:v.z;}
double sound(G a){return std::sqrt(gam*a.p/a.rho);}
bool finite(V v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
bool ok(G a){
    return a.rho>0.&&a.p>0.&&std::isfinite(a.rho)&&std::isfinite(a.p)&&finite(a.v)&&
        std::isfinite(a.p/a.rho)&&std::isfinite(dot(a.v,a.v));
}
Q amount(G a){return {a.rho,a.v*a.rho,a.p/gm+.5*a.rho*dot(a.v,a.v)};}
G gasOf(Q a){
    if(!(a.mass>0.))return {};
    const auto v=a.momentum*(1./a.mass);
    return {a.mass,v,(a.energy-.5*dot(v,a.momentum))*gm};
}
double up(double a,double b,double c){
    const double l=b-a,r=c-b;
    return l*r>0?b+std::copysign(.5*std::min(std::abs(l),std::abs(r)),l):b;
}
G limited(G a,G b,G c){
    return {up(a.rho,b.rho,c.rho),{up(a.v.x,b.v.x,c.v.x),up(a.v.y,b.v.y,c.v.y),up(a.v.z,b.v.z,c.v.z)},up(a.p,b.p,c.p)};
}
template<int K> Q flux(G a,Q q){
    const double u=component(a.v,K);
    return {q.mass*u,q.momentum*u+basis[K]*a.p,(q.energy+a.p)*u};
}
// Restore the contact wave. In a near vacuum keep the two-wave HLL flux.
template<int K> Q face(G a,G b){
    const double u=component(a.v,K),v=component(b.v,K),c=sound(a),d=sound(b);
    const double l=std::min(u-c,v-d),r=std::max(u+c,v+d);
    const Q A=amount(a),B=amount(b);
    const Q L=flux<K>(a,A),R=flux<K>(b,B);
    if(l>=0.)return L;
    if(r<=0.)return R;
    const double al=a.rho*(l-u),br=b.rho*(r-v);
    const double w=(b.p-a.p+al*u-br*v)/(al-br);
    const bool left=w>=0.;
    const G q=left?a:b;
    const double s=left?l:r,t=left?u:v,f=left?al:br;
    const double p=q.p+f*(w-t);
    if(l<w&&w<r&&p>0.){
        const double rho=f/(s-w);
        const Q initial=left?A:B;
        const Q star{rho,(q.v+basis[K]*(w-t))*rho,((s-t)*initial.energy-q.p*t+p*w)/(s-w)};
        if(star.energy>.5*dot(star.momentum,star.momentum)/rho)
            return (left?L:R)+(star-initial)*s;
    }
    return (L*r-R*l+(B-A)*(l*r))*(1./(r-l));
}
// Low-Mach velocity reconstruction inspired by Thornber et al. (JCP 2008).
// Keep contacts tangentially upwinded. Retain unmodified states near a
// pressure jump of 25% or more, or if either side is sonic. Interior only:
// open boundaries retain their far-field Riemann problem and acoustic CFL.
double jumpScale(G a,G b){
    const double ma=dot(a.v,a.v)*a.rho/(gam*a.p),mb=dot(b.v,b.v)*b.rho/(gam*b.p);
    const double ratio=std::abs(a.p-b.p)/std::min(a.p,b.p);
    return std::min(1.,std::max(std::sqrt(std::max(ma,mb)),4.*ratio));
}
template<int K> Q interior(G a,G b,F::Reconstruction reconstruction){
    if(reconstruction!=F::Reconstruction::standard){
        const double scale=jumpScale(a,b);
        if(scale<1.){
            const V jump=b.v-a.v;
            const V shift=basis[K]*component(jump,K)*(.5*(1.-scale));
            a.v=a.v+shift;b.v=b.v-shift;
        }
    }
    return face<K>(a,b);
}
double wallPressure(G a,double w){
    const double c=sound(a),t=(gam+1.)*.25*w;
    if(w>=0.)return a.p+a.rho*w*(t+std::sqrt(t*t+c*c));
    return a.p*std::pow(std::max(0.,1.+.5*gm*w/c),2.*gam/gm);
}
// Each fixed chunk writes only its own lines. Reductions always use chunk
// order, including on a single thread. No parallel backend required off MSVC.
constexpr int pieces=48;
template<class Fn> void batches(int n,bool parallel,Fn step){
    std::array<int,pieces> ids{};
    for(int i=0;i<pieces;i++)ids[i]=i;
    auto work=[&](int k){step(k,k*n/pieces,(k+1)*n/pieces);};
#ifdef _MSC_VER
    if(parallel){std::for_each(std::execution::par,ids.begin(),ids.end(),work);return;}
#else
    (void)parallel;
#endif
    for(int i:ids)work(i);
}
}
double GasVolume::mach(const Gas& a){return std::sqrt(dot(a.v,a.v))/sound(a);}
GasVolume::GasVolume(Setup p,std::span<const Gas> field,std::span<const std::uint8_t> solid):setup_(p){
    const auto [nx,ny,nz]=p.cells;
    for(int n:p.cells)if(n<4||n>2048)throw std::invalid_argument("gas volume axis");
    if(int64_t(nx)*ny*nz>1048576||!(p.dx>=1e-7&&p.dx<=1e6)||!ok(p.air)||!ok(gasOf(amount(p.air)))||
        !finite(p.pivot)||!(p.mu>=0.&&p.mu<=100&&p.conductivity>=0.&&p.conductivity<=1.e5&&
        p.wallKelvin>=0.&&p.wallKelvin<=1e4)||int(p.edge)<0||int(p.edge)>3||
        int(p.reconstruction)<0||int(p.reconstruction)>int(Reconstruction::mirrored))
        throw std::invalid_argument("gas volume setup");
    size_=nx*ny*nz;jump_={1,nx,nx*ny};
    if((!field.empty()&&field.size()!=size_t(size_))||(!solid.empty()&&solid.size()!=size_t(size_)))
        throw std::invalid_argument("gas volume arrays");
    solid_.resize(size_);prim_.resize(size_);state_.resize(size_);trial_.resize(size_);delta_.resize(size_);
    for(int i=0;i<size_;i++){
        if(!solid.empty()&&solid[i]){
            const int x=i%nx,y=i/nx%ny,z=i/(nx*ny);
            if(!x||x==nx-1||!z||z==nz-1||y==ny-1||(!y&&p.edge!=Edge::ground))
                throw std::invalid_argument("gas volume boundary overlap");
            solid_[i]=1;continue;
        }
        const auto a=field.empty()?p.air:field[i];
        if(!ok(a)||!ok(gasOf(amount(a))))throw std::invalid_argument("gas volume initial state");
        state_[i]=amount(a);
    }
    initial_=total();
}
int GasVolume::index(I p)const{
    for(int k=0;k<3;k++)if(p[k]<0||p[k]>=setup_.cells[k])throw std::out_of_range("gas volume sample");
    return p[0]+jump_[1]*p[1]+jump_[2]*p[2];
}
bool GasVolume::solid(I p)const{return solid_[index(p)]!=0;}
GasVolume::Gas GasVolume::gas(I p)const{
    const int i=index(p);if(solid_[i])throw std::domain_error("gas sample in body");return gasOf(state_[i]);
}
GasVolume::Amount GasVolume::total()const{
    Q sum{},c{};
    for(auto a:state_){auto x=a-c,b=sum+x;c=(b-sum)-x;sum=b;}
    const auto d=setup_.dx;return sum*(d*d*d);
}
GasVolume::Amount GasVolume::residual()const{
    auto r=total()-initial_-stats_.boundaryIn;
    r.momentum=r.momentum+stats_.integrated.force();
    r.energy+=stats_.integrated.watts;
    return r;
}
template<int K> void GasVolume::line(int at,Rate& result){
    const auto& p=setup_;
    const int n=p.cells[K],stride=jump_[K];
    const V normal=basis[K];
    const bool repeat=p.edge==Edge::periodic;
    const double h=p.dx,inv=1./h;
    const V ambient=normal*p.air.p;
    auto position=[&](int i){
        return V{(i%p.cells[0]+.5)*h,(i/jump_[1]%p.cells[1]+.5)*h,(i/jump_[2]+.5)*h};
    };
    // Exposed solid faces alone receive pressure, viscous traction and heat.
    // The coincident gas flux has the opposite sign. Ground is slip/adiabatic.
    auto wall=[&](int i,double sign,bool body){
        const G q=prim_[i];
        const V out=normal*sign;
        const double u=dot(q.v,out);
        const V pressure=out*(wallPressure(q,p.reconstruction==Reconstruction::mirrored?u*jumpScale(q,q):u)-p.air.p);
        const V viscous=body?(q.v+out*(u/3.))*(2.*p.mu*inv):V{};
        const double heat=body&&p.wallKelvin>0.?2.*p.conductivity*inv*(temperature(q)-p.wallKelvin):0.;
        const Q leaving{0.,pressure+viscous,heat};
        delta_[i]=delta_[i]-leaving;
        if(body){
            const V r=position(i)+out*(.5*h)-p.pivot;
            const V adjust=pressure-out*(q.p-p.air.p);
            result.body=result.body+Loads{pressure,viscous,cross(r,leaving.momentum),heat,adjust,
                sign>0?pressure:V{},sign<0?pressure:V{}};
        }else result.in=result.in-leaving;
    };
    auto ext=[&](int i,int side){
        if(solid_[i])return;
        if(p.edge==Edge::sealed||(K==1&&side<0&&p.edge==Edge::ground)){wall(i,side,false);return;}
        const auto a=prim_[i];
        Q f=side<0?face<K>(p.air,a):face<K>(a,p.air);
        f.momentum=f.momentum-ambient;
        f=f*double(-side);
        delta_[i]=delta_[i]+f;result.in=result.in+f;
    };
    if(!repeat){ext(at,-1);ext(at+(n-1)*stride,1);}
    // Tangential derivatives of the face velocity. One-sided near a solid.
    auto gradient=[&](int i,int k){
        const int s=jump_[k],len=p.cells[k],v=i/s%len;
        const int lo=v?i-s:repeat?i+s*(len-1):i;
        const int hi=v+1<len?i+s:repeat?i-s*(len-1):i;
        const int a=solid_[lo]?i:lo,b=solid_[hi]?i:hi;
        return (prim_[b].v-prim_[a].v)*(inv*((a==i||b==i)?1.:.5));
    };
    for(int j=0;j<n-1+int(repeat);j++){
        const int a=at+j*stride,b=j+1==n?at:a+stride;
        if(solid_[a]||solid_[b]){
            if(!solid_[a])wall(a,1.,true);
            if(!solid_[b])wall(b,-1.,true);
            continue;
        }
        const int prev=j?a-stride:repeat?at+(n-1)*stride:a;
        const int next=j+2<n?b+stride:repeat?at+((j+2)%n)*stride:b;
        const auto g=prim_[a],d=prim_[b];
        Q f=interior<K>(solid_[prev]?g:limited(prim_[prev],g,d),solid_[next]?d:limited(prim_[next],d,g),p.reconstruction);
        f.momentum=f.momentum-ambient;
        if(p.mu>0.){
            V deriv[3]{};
            for(int k=0;k<3;k++)deriv[k]=k==K?(d.v-g.v)*inv:(gradient(a,k)+gradient(b,k))*.5;
            const double div=deriv[0].x+deriv[1].y+deriv[2].z;
            const V transpose{component(deriv[0],K),component(deriv[1],K),component(deriv[2],K)};
            const V stress=(deriv[K]+transpose-normal*((2./3.)*div))*p.mu;
            f.momentum=f.momentum-stress;f.energy-=dot(stress,(g.v+d.v)*.5);
        }
        if(p.conductivity>0.)f.energy-=p.conductivity*(temperature(d)-temperature(g))*inv;
        delta_[a]=delta_[a]-f;delta_[b]=delta_[b]+f;
    }
}
GasVolume::Rate GasVolume::rhs(const std::vector<Q>& values){
    const auto& p=setup_;
    std::array<Rate,pieces> partial{};
    auto speed=[&](G a){
        const double diffuse=std::max(4.*p.mu/3.,p.conductivity/cv)/a.rho;
        return std::abs(a.v.x)+std::abs(a.v.y)+std::abs(a.v.z)+3.*sound(a)+12.*diffuse/p.dx;
    };
    const bool parallel=p.parallel&&size_>=24000;
    batches(size_,parallel,[&](int slot,int lo,int hi){
        double top=speed(p.air);
        for(int i=lo;i<hi;i++){
            delta_[i]={};
            if(solid_[i])continue;
            const auto a=prim_[i]=gasOf(values[i]);
            top=std::max(top,speed(a));
        }
        partial[slot].signal=top;
    });
    // A sweep partitions the *lines*, never the cells sharing a face.
    for(int k=0;k<3;k++){
        const int stride=jump_[k],n=p.cells[k];
        batches(size_/n,parallel,[&](int slot,int lo,int hi){
            for(int j=lo;j<hi;j++){
                const int first=(j/stride)*(n*stride)+j%stride;
                if(k==0)line<0>(first,partial[slot]);
                else if(k==1)line<1>(first,partial[slot]);
                else line<2>(first,partial[slot]);
            }
        });
    }
    Rate r{};
    for(const auto& a:partial){
        r.in=r.in+a.in;r.body=r.body+a.body;r.signal=std::max(a.signal,r.signal);
    }
    return r;
}
bool GasVolume::stage(double dt,bool finish){
    std::array<int,pieces> errors{};
    batches(size_,setup_.parallel&&size_>=24000,[&](int slot,int lo,int hi){
        const double f=dt/setup_.dx;
        for(int i=lo;i<hi;i++)if(!solid_[i]){
            const auto d=delta_[i]*f;
            trial_[i]=finish?(state_[i]+trial_[i]+d)*.5:state_[i]+d;
            if(!ok(gasOf(trial_[i]))){errors[slot]=1;return;}
        }
    });
    return std::none_of(errors.begin(),errors.end(),[](int a){return a!=0;});
}
double GasVolume::step(double limit){
    if(!(limit>0.&&std::isfinite(limit)))throw std::invalid_argument("volume duration");
    const double h=setup_.dx;
    for(int retry=0;retry<=12;retry++){
        const Rate first=rhs(state_);
        const auto dt=std::min(limit,.45*h/first.signal);
        if(!(dt>0.&&stats_.time+dt>stats_.time))throw std::runtime_error("volume time underflow");
        limit=.5*dt;
        if(!stage(dt,false))continue;
        const Rate second=rhs(trial_);
        const double cfl=dt/h*std::max(first.signal,second.signal);
        if(!(cfl<=.6)||!stage(dt,true))continue;
        const auto load=(first.body+second.body)*(.5*h*h);
        if(!finite(load.force())||!finite(load.torque)||!std::isfinite(load.watts))
            throw std::overflow_error("volume loads");
        stats_.boundaryIn=stats_.boundaryIn+(first.in+second.in)*(.5*h*h*dt);
        stats_.last=load;stats_.integrated=stats_.integrated+load*dt;
        stats_.time+=dt;stats_.dt=dt;stats_.courant=cfl;stats_.steps++;stats_.retries+=retry;
        state_.swap(trial_);return dt;
    }
    throw std::runtime_error("no positive volume step");
}
GasVolume GasVolume::resampled(bool refine)const{
    auto p=setup_;
    for(auto& n:p.cells){
        if(!refine&&n%2)throw std::invalid_argument("odd volume axis");
        n=refine?2*n:n/2;
    }
    p.dx*=refine?.5:2.;
    GasVolume out(p);
    const auto [nx,ny,nz]=p.cells;
    for(int z=0;z<nz;z++)for(int y=0;y<ny;y++)for(int x=0;x<nx;x++){
        const auto to=out.index({x,y,z});
        const auto base=refine?index({x/2,y/2,z/2}):index({2*x,2*y,2*z});
        const auto bit=solid_[base];out.solid_[to]=bit;
        if(refine){out.state_[to]=state_[base];continue;}
        if(bit&&(!x||!z||x+1==nx||y+1==ny||z+1==nz||(!y&&p.edge!=Edge::ground)))
            throw std::invalid_argument("restriction touches boundary");
        Amount all{};
        for(int i=0;i<8;i++){
            const int from=base+(i&1)+((i>>1)&1)*jump_[1]+(i>>2)*jump_[2];
            if(bit!=solid_[from])throw std::invalid_argument("unresolved volume wall");
            all=all+state_[from];
        }
        out.state_[to]=all*.125;
    }
    out.stats_=stats_;out.initial_=initial_;
    return out;
}
}
