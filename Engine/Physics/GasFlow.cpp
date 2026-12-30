#include "GasFlow.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ge::physics {
namespace {
using G=GasFlow::Gas;
using Q=GasFlow::Amount;
constexpr double gm=GasFlow::gamma-1;
bool ok(G g){
    return g.rho>0. && g.p>0. && std::isfinite(g.rho)&&std::isfinite(g.p)&&
           std::isfinite(g.u)&&std::isfinite(g.v);
}
Q conserved(G g){
    return {g.rho,g.rho*g.u,g.rho*g.v,g.p/gm+.5*g.rho*(g.u*g.u+g.v*g.v)};
}
G decode(Q q){
    if(!(q.mass>0.))return {};
    const double inv=1./q.mass;
    return {q.mass,q.x*inv,q.y*inv,gm*(q.energy-.5*inv*(q.x*q.x+q.y*q.y))};
}
double slope(double lo,double x,double hi){
    const double a=x-lo,b=hi-x;
    return a*b>0?std::copysign(.5*std::min(std::abs(a),std::abs(b)),a):0.;
}
G towards(G a,G b,G c){
    return {b.rho+slope(a.rho,b.rho,c.rho),b.u+slope(a.u,b.u,c.u),
            b.v+slope(a.v,b.v,c.v),b.p+slope(a.p,b.p,c.p)};
}
template<bool Y> double normal(G q){return Y?q.v:q.u;}
template<bool Y> Q flux(G q,Q value){
    const double un=normal<Y>(q);
    Q f=value*un;
    (Y?f.y:f.x)+=q.p;f.energy+=un*q.p;
    return f;
}
template<bool Y> Q hll(G l,G r){
    const double a=GasFlow::sound(l),b=GasFlow::sound(r);
    const double sl=std::min(normal<Y>(l)-a,normal<Y>(r)-b);
    const double sr=std::max(normal<Y>(l)+a,normal<Y>(r)+b);
    const auto L=conserved(l),R=conserved(r);
    const auto fl=flux<Y>(l,L),fr=flux<Y>(r,R);
    if(sl>=0.)return fl;
    if(sr<=0.)return fr;
    return (fl*sr-fr*sl+(R-L)*(sl*sr))*(1./(sr-sl));
}
// Symmetric Riemann problem at a slip wall. Away from the wall use the
// isentropic expansion branch (including vacuum), towards it use the shock.
template<bool Y> Q wall(G q,double sign){
    const auto c=GasFlow::sound(q);
    const double w=sign*normal<Y>(q);
    const double t=(GasFlow::gamma+1)*w*.25;
    const double p=w>=0.?q.p+q.rho*w*(t+std::sqrt(t*t+c*c)):
        q.p*std::pow(std::max(0.,1.+.5*gm*w/c),2.*GasFlow::gamma/gm);
    return {0.,Y?0.:p,Y?p:0.,0.};
}
}
double GasFlow::sound(Gas q){return std::sqrt(gamma*q.p/q.rho);}
double GasFlow::temperature(Gas q){return q.p/(R*q.rho);}
double GasFlow::mach(Gas q){return std::hypot(q.u,q.v)/sound(q);}
GasFlow::GasFlow(int nx,int ny,double dx,Edge edge,Gas ambient,
    std::span<const Gas> field,std::span<const std::uint8_t> solids):
    nx_(nx),ny_(ny),dx_(dx),edge_(edge),ambient_(ambient){
    if(nx<4||ny<2||nx>4096||ny>4096||nx*ny>1048576||!(dx>=1e-7&&dx<=1e6)||
       (edge!=Edge::sealed&&edge!=Edge::duct&&edge!=Edge::exterior)||
       !ok(ambient)||!ok(decode(conserved(ambient))))throw std::invalid_argument("gas domain");
    const auto n=size_t(nx*ny);
    if((!field.empty()&&field.size()!=n)||(!solids.empty()&&solids.size()!=n))
        throw std::invalid_argument("gas field size");
    solid_.resize(n);state_.resize(n);trial_.resize(n);delta_.resize(n);prim_.resize(n);
    for(size_t i=0;i<n;i++){
        if(!solids.empty()&&solids[i]){
            const int col=int(i)%nx;
            if(i<size_t(nx)||i>=n-nx||!col||col==nx-1)throw std::invalid_argument("gas wall touches boundary");
            solid_[i]=1;continue;
        }
        auto a=field.empty()?ambient:field[i];
        if(!ok(a)||!ok(decode(conserved(a))))throw std::invalid_argument("gas state");
        state_[i]=conserved(a);
    }
    initial_=total();
}
int GasFlow::index(int x,int y)const{
    if(x<0||x>=nx_||y<0||y>=ny_)throw std::out_of_range("gas sample");
    return y*nx_+x;
}
bool GasFlow::solid(int x,int y)const{return solid_[index(x,y)]!=0;}
GasFlow::Gas GasFlow::gas(int x,int y)const{
    const int i=index(x,y);
    if(solid_[i])throw std::domain_error("sample inside wall");
    return decode(state_[i]);
}
GasFlow::Amount GasFlow::total()const{
    Amount sum{},correction{};
    for(const auto& a:state_){
        const auto d=a-correction,updated=sum+d;
        correction=(updated-sum)-d;sum=updated;
    }
    return sum*(dx_*dx_);
}
GasFlow::Rate GasFlow::rhs(const std::vector<Amount>& values){
    Rate r{};
    std::fill(delta_.begin(),delta_.end(),Amount{});
    for(size_t i=0;i<values.size();i++)if(!solid_[i]){
        const auto a=prim_[i]=decode(values[i]);
        r.speed=std::max(r.speed,std::abs(a.u)+std::abs(a.v)+2.*sound(a));
    }
    if(edge_!=Edge::sealed)
        r.speed=std::max(r.speed,std::abs(ambient_.u)+std::abs(ambient_.v)+2.*sound(ambient_));
    // Visit each face exactly once. Flux at a shared face changes the two
    // adjacent cells by equal and opposite amounts, even on retry.
    auto faces=[&]<bool Y>(){
        const int stride=Y?nx_:1,n=Y?ny_:nx_;
        for(int l=0;l<nx_*ny_;++l){
            const int k=Y?l/nx_:l%nx_;
            const auto a=prim_[l];
            if(k==0){
                const auto f=edge_==Edge::sealed||(Y&&edge_==Edge::duct)?
                    wall<Y>(a,-1.):hll<Y>(ambient_,a);
                delta_[l]=delta_[l]+f;r.in=r.in+f;
            }
            if(k==n-1){
                const auto f=edge_==Edge::sealed||(Y&&edge_==Edge::duct)?
                    wall<Y>(a,1.):Y?hll<Y>(a,ambient_):flux<Y>(a,values[l]);
                delta_[l]=delta_[l]-f;r.in=r.in-f;continue;
            }
            const int b=l+stride;
            if(solid_[l]){
                if(!solid_[b]){
                    const auto f=wall<Y>(prim_[b],-1.);
                    delta_[b]=delta_[b]+f;r.body=r.body-f;
                }
            }else if(solid_[b]){
                const auto f=wall<Y>(a,1.);
                delta_[l]=delta_[l]-f;r.body=r.body+f;
            }else{
                const auto other=prim_[b];
                const auto L=k>0&&!solid_[l-stride]?towards(prim_[l-stride],a,other):a;
                const auto R=k+2<n&&!solid_[b+stride]?towards(prim_[b+stride],other,a):other;
                const auto f=hll<Y>(L,R);
                delta_[l]=delta_[l]-f;delta_[b]=delta_[b]+f;
            }
        }
    };
    faces.template operator()<false>();faces.template operator()<true>();
    return r;
}
double GasFlow::step(double limit){
    if(!(limit>0.&&std::isfinite(limit)))throw std::invalid_argument("gas time");
    for(unsigned retry=0;retry<=12;retry++){
        const auto a=rhs(state_);
        const double dt=std::min(limit,.45*dx_/a.speed);
        if(!(dt>0.&&stats_.time+dt>stats_.time))throw std::runtime_error("gas time underflow");
        limit=dt*.5;
        bool valid=true;
        for(size_t i=0;i<state_.size();i++)if(!solid_[i]){
            trial_[i]=state_[i]+delta_[i]*(dt/dx_);
            if(!ok(decode(trial_[i]))){valid=false;break;}
        }
        if(!valid)continue;
        const auto b=rhs(trial_);
        const double cfl=std::max(a.speed,b.speed)*dt/dx_;
        if(!(cfl<=.6))continue;
        for(size_t i=0;i<state_.size();i++)if(!solid_[i]){
            trial_[i]=(state_[i]+trial_[i]+delta_[i]*(dt/dx_))*.5;
            if(!ok(decode(trial_[i]))){valid=false;break;}
        }
        if(!valid)continue;
        const auto force=(a.body+b.body)*(.5*dx_);
        stats_.bodyImpulse=stats_.bodyImpulse+force*dt;
        stats_.boundaryIn=stats_.boundaryIn+(a.in+b.in)*(.5*dx_*dt);
        stats_.forceX=force.x;stats_.forceY=force.y;
        stats_.time+=dt;stats_.dt=dt;stats_.courant=cfl;
        stats_.steps++;stats_.retries+=retry;
        state_.swap(trial_);
        return dt;
    }
    throw std::runtime_error("no positive gas step");
}
GasFlow GasFlow::resampled(bool refine)const{
    if(!refine&&(nx_%2||ny_%2))throw std::invalid_argument("unaligned domain");
    const int w=refine?nx_*2:nx_/2,h=refine?ny_*2:ny_/2;
    GasFlow out(w,h,refine?dx_*.5:dx_*2,edge_,ambient_);
    for(int y=0;y<h;y++)for(int x=0;x<w;x++){
        const int to=y*w+x;
        const int from=refine?(y/2)*nx_+x/2:y*2*nx_+x*2;
        const auto s=solid_[from];
        out.solid_[to]=s;
        if(refine)out.state_[to]=state_[from];
        else{
            if(s!=solid_[from+1]||s!=solid_[from+nx_]||s!=solid_[from+nx_+1]||
                (s&&(!y||!x||x==w-1||y==h-1)))throw std::invalid_argument("unaligned gas wall");
            out.state_[to]=(state_[from]+state_[from+1]+state_[from+nx_]+state_[from+nx_+1])*.25;
        }
    }
    out.initial_=initial_;out.stats_=stats_;
    return out;
}
}
