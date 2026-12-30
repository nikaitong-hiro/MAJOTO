#include "Physics/Shallow.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace ge::physics::water {
namespace {
constexpr double g=9.81,dry=1.e-9;
struct Moving {
    double h,u,v,c;
    Moving(const Column& a,double sill,bool axis){
        h=std::max(0.,a.h+(a.bed-sill));
        const double inv=h>dry?1./a.h:0.;
        u=(axis?a.qz:a.qx)*inv;
        v=(axis?a.qx:a.qz)*inv;
        c=std::sqrt(g*h);
    }
};
void wall(double lambda,const Column& c,double q,double sign,double& target,double& external);
// One shared numerical flux per face. Hydrostatic reconstruction at the higher
// bed uses the equilibrium pressure on each side as the bed source term.
template<bool Z>
inline double face(const Column& a,const Column& b,Column& left,Column& right,
                   double lambda,double opening,double& external,double* sediment=nullptr,
                   Exchange* audit=nullptr,double area=0.){
    if(a.h==0 && b.h==0) return 0;
    auto& ln=Z?left.qz:left.qx;auto& rn=Z?right.qz:right.qx;
    auto& lt=Z?left.qx:left.qz;auto& rt=Z?right.qx:right.qz;
    if(opening<1){
        const double fraction=lambda*(1-opening);
        // A closed panel shields each side from the opposite bed elevation.
        wall(fraction,a,Z?a.qz:a.qx,1,ln,external);
        wall(fraction,b,Z?b.qz:b.qx,-1,rn,external);
        if(opening==0) return 0;
    }
    const double sill=std::max(a.bed,b.bed);
    Moving l(a,sill,Z),r(b,sill,Z);
    const double wave=std::max(std::abs(l.u)+l.c,std::abs(r.u)+r.c);
    const double scale=.5*lambda*opening;
    const double plus=scale*l.h*(l.u+wave),minus=scale*r.h*(r.u-wave);
    const double mass=plus+minus;
    const double tangential=plus*l.v+minus*r.v;
    const double normal=plus*l.u+minus*r.u;
    const double slope=scale*.5*g*(l.h*l.h-r.h*r.h);
    const double mud=(a.h>dry?plus*a.s/a.h:0)+(b.h>dry?minus*b.s/b.h:0);
    // Sample each side of the live face independently after any wall reaction.
    Column beforeL{},beforeR{};
    if(audit){beforeL=left;beforeR=right;}
    left.h-=mass;right.h+=mass;
    ln+=slope-normal;rn+=slope+normal;external+=2*slope;
    lt-=tangential;rt+=tangential;
    left.s-=mud;right.s+=mud;
    if(sediment) *sediment+=mud;
    if(audit)audit->inspect(beforeL,beforeR,left,right,slope,area);
    return mass;
}
void wall(double lambda,const Column& c,double q,double sign,double& target,double& external){
    if(c.h<=dry) return;
    const double u=q/c.h;
    const double delta=-lambda*q*(sign*u+std::abs(u)+std::sqrt(g*c.h));
    target+=delta;external+=delta;
}
}
Grid::Grid(int x,int z,double spacing):nx_(x),nz_(z),dx_(spacing){
    if(x<1 || z<1 || x>2048 || z>2048 || !(spacing>0 && spacing<100))
        throw std::invalid_argument("water grid dimensions");
    cells_.resize(std::size_t(x)*z);stage_.resize(cells_.size());
}
const Column& Grid::sample(double px,double pz) const{
    return at(int(std::clamp(px/dx_,0.,double(nx_-1))),int(std::clamp(pz/dx_+.5*nz_,0.,double(nz_-1))));
}
Column& Grid::sample(double px,double pz){return const_cast<Column&>(std::as_const(*this).sample(px,pz));}
void Exchange::inspect(const Column& a,const Column& b,const Column& left,const Column& right,
                       double source,double area){
    auto book=[&](Flux& f,const Column& in,const Column& out,double side){
        f.volume+=side*(out.h-in.h)*area;
        f.soil+=side*(out.s-in.s)*area;
        f.x+=side*(out.qx-in.qx-source)*area*1000.;
        f.z+=side*(out.qz-in.qz)*area*1000.;
    };
    book(upstreamLoss,a,left,-1.);
    book(downstreamGain,b,right,1.);
}
double Grid::step(double dt,const Boundary& bc,Balance& sums,Audit* audit){
    if(!(dt>0 && dt<=.1 && bc.open>=0 && bc.open<=1)) throw std::invalid_argument("water step");
    const double lambda=dt/dx_,cell=area();
    stage_=cells_;
    double xforce=0,zforce=0,admitted=0,through=0,load=0;
    double removed=0,settled=0,gate_mud=0,seam_mud=0;
    auto* old=cells_.data();auto* next=stage_.data();
    const int gate=bc.dam?int(16/dx_):-1;
    const int seam=bc.dam?int(36/dx_):-1;
    for(int j=0;j<nz_;++j){
        const double lateral=std::abs(z(j));
        const int row=j*nx_;
        for(int i=0;i<nx_;++i){
            int k=row+i;
            const auto& a=old[k];
            auto& out=next[k];
            if(i+1<nx_){
                double fraction=1;
                if(i+1==gate){
                    fraction=lateral<2?bc.open:(lateral<5 && bc.breach?1.:0.);
                    if(lateral>=2 && lateral<5 && !bc.breach){
                        double h=old[k+1].h;
                        load+=std::max(0.,a.h*a.h-h*h)*.5*g*1000*dx_*dt;
                    }
                }
                double* sediment=i+1==gate?&gate_mud:i+1==seam?&seam_mud:nullptr;
                Exchange* seamAudit=!audit?nullptr:i+1==gate?&audit->gate:i+1==seam?&audit->seam:nullptr;
                double flow=face<false>(a,old[k+1],out,next[k+1],lambda,fraction,xforce,sediment,seamAudit,cell);
                if(i+1==gate) admitted+=flow;
                if(i+1==seam) through+=flow;
            }else wall(lambda,a,a.qx,1,out.qx,xforce);
            if(!i) wall(lambda,a,a.qx,-1,out.qx,xforce);
            if(j+1<nz_) face<true>(a,old[k+nx_],out,next[k+nx_],lambda,1,zforce);
            else wall(lambda,a,a.qz,1,out.qz,zforce);
            if(!j) wall(lambda,a,a.qz,-1,out.qz,zforce);
        }
    }
    for(int j=0;j<nz_;++j) for(int i=0;i<nx_;++i){
        auto& c=next[j*nx_+i];
        if(!(c.h>=-1.e-12 && c.h<100 && c.s>=-1.e-12 && c.s<50)) throw std::runtime_error("water positivity failure");
        c.h=std::max(0.,c.h);c.s=std::max(0.,c.s);
        if(c.h<=dry){
            xforce-=c.qx;zforce-=c.qz;c.qx=0;c.qz=0;
            if(!bc.externalBed&&c.s>0){c.bed+=c.s;settled+=c.s*cell;c.s=0;}
            continue;
        }
        double speed=std::sqrt(c.qx*c.qx+c.qz*c.qz)/c.h;
        if(!(lambda*(speed+std::sqrt(g*c.h))<.47)) throw std::runtime_error("water CFL exceeded");
        if(bc.friction){
            double factor=1./(1+dt*.018*speed/std::max(.05,c.h));
            xforce+=c.qx*(factor-1);zforce+=c.qz*(factor-1);
            c.qx*=factor;c.qz*=factor;speed*=factor;
        }
        if(bc.erosion && x(i)>=18){
            // Erode the mobile layer; transport as another conserved component.
            double capacity=.004*std::min(c.h,1.)*std::max(0.,speed-1.3);
            double delta=(capacity-c.s)*dt*(capacity>c.s?1.4:2.2);
            delta=std::clamp(delta,-c.s,std::max(0.,c.bed+.32));
            c.s+=delta;c.bed-=delta;
            removed+=std::max(0.,delta)*cell;settled+=std::max(0.,-delta)*cell;
        }
    }
    sums.gate+=admitted*cell;sums.seam+=through*cell;
    sums.gate_sediment+=gate_mud*cell;sums.seam_sediment+=seam_mud*cell;
    sums.removed+=removed;sums.settled+=settled;
    sums.external_x+=xforce*cell;sums.external_z+=zforce*cell;
    cells_.swap(stage_);
    return load;
}
Grid Grid::convert(bool finer) const{
    if(!finer && (nx_%2 || nz_%2)) throw std::invalid_argument("uneven water grid");
    Grid dest(finer?2*nx_:nx_/2,finer?2*nz_:nz_/2,finer?dx_*.5:dx_*2);
    for(int j=0;j<dest.nz();++j) for(int i=0;i<dest.nx();++i){
        auto& to=dest.at(i,j);
        if(finer) to=at(i/2,j/2);
        else{
            const auto& a=at(2*i,2*j);const auto& b=at(2*i+1,2*j);
            const auto& c=at(2*i,2*j+1);const auto& d=at(2*i+1,2*j+1);
            // Scale only after pairwise summation so subdivided subnormal depths survive.
            auto mean=[&](double Column::*field){
                return ((a.*field+b.*field)+(c.*field+d.*field))*.25;
            };
            to={mean(&Column::h),mean(&Column::qx),mean(&Column::qz),mean(&Column::s),mean(&Column::bed)};
        }
    }
    return dest;
}
Frame Grid::measure() const{
    Frame m;
    for(int j=0;j<nz_;++j) for(int i=0;i<nx_;++i){
        auto& c=at(i,j);
        auto px=x(i),pz=z(j);
        m.volume[px<16?0:px<36?1:2]+=c.h*area();
        m.soil[px<16?0:px<36?1:2]+=(c.bed+c.s)*area();
        m.qx+=c.qx*area();m.qz+=c.qz*area();
        m.bed+=c.bed*area();m.s+=c.s*area();m.minimum=std::min(m.minimum,c.h);
        if(px>=16 && c.h>.05) m.area+=area();
        if(px>=36 && pz>=7) m.bypass+=c.h*area();
        if(px>=43 && px<44 && std::abs(pz)<5){
            m.depth+=c.h*area()*.1;m.level+=(c.bed+c.h)*area()*.1;
        }
        if(px>18 && std::abs(pz)<5) m.scour=std::max(m.scour,-c.bed);
    }
    return m;
}
double reference_bed(double x,double z,bool diversion){
    if(x<16) return std::abs(z)<12?0.:6.;
    if(std::abs(z)<5) return 0;
    if(diversion && ((x>=24 && x<33 && z>=5 && z<15) || (x>=33 && z>=7 && z<15))) return 0;
    return std::abs(z)<7?1.85:2.6;
}
Grid channel(bool fine,bool diversion){
    Grid grid(fine?128:64,fine?64:32,fine?.5:1);
    for(int j=0;j<grid.nz();++j) for(int i=0;i<grid.nx();++i){
        auto& c=grid.at(i,j);
        c.bed=reference_bed(grid.x(i),grid.z(j),diversion);
        if(grid.x(i)<16 && c.bed==0) c.h=5;
    }
    return grid;
}
}
