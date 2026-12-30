#pragma once
#include "Physics/FlowStudy.hpp"
#include <limits>
#include <span>
#include <vector>

namespace ge::physics {
// Compare two integrals on the same mask. Upper/lower wall forces are
// time-averaged normals. Their sum is invariant to a uniform pressure offset.
// Geometry and coefficients are built once, independent of the flow history.
class WingPressure {
public:
    using V=FlowStudy::V;
    struct Panel {
        double x0,x1,front0,front1,back0,back1,force;
        double area()const{return (x1-x0)*.5*((back0-front0)+(back1-front1));}
        // Exact overlap of a swept trapezoid and an axis-aligned subcell.
        double overlap(double left,double right,double low,double high)const{
            double a=std::max(left,x0),b=std::min(right,x1);
            if(b<=a||high<=low)return 0.;
            const double u=(a-x0)/(x1-x0),v=(b-x0)/(x1-x0);
            // Mean positive part of a linear function on this X interval.
            auto positive=[](double p,double q){
                if(p<q)std::swap(p,q);
                if(p<=0.)return 0.;
                return q>=0.?.5*(p+q):.5*p*(p/(p-q));
            };
            auto length=[&](double start,double end){
                double p=std::lerp(start,end,u),q=std::lerp(start,end,v);
                return positive(p-low,q-low)-positive(p-high,q-high);
            };
            return (b-a)*std::clamp(length(back0,back1)-length(front0,front1),0.,high-low);
        }
    };
    struct Tap {
        int upper,lower,panel;
        double x,z,area,lattice;
    };
    struct Load {
        double area{},tunnel{},lattice{};
        Load& operator+=(const Load& l){
            area+=l.area;tunnel+=l.tunnel;lattice+=l.lattice;
            return *this;
        }
        double difference()const{return tunnel-lattice;}
    };
    // Match the pitch actually applied to the model, preserving each
    // horseshoe's vertical force when changing its projected footprint.
    static std::vector<Panel> project(std::span<const V> nodes,std::span<const double> loads,
                                      int nx,int nz,double pitch){
        if(nx<=0||nz<=0||nx>1536/nz||nodes.size()!=std::size_t((nx+1)*(nz+1))||
           loads.size()!=std::size_t(nx*nz)||!std::isfinite(pitch))
            throw std::invalid_argument("invalid pressure lattice");
        const double co=std::cos(pitch),si=std::sin(pitch);
        auto z=[&](V v){return v.z*co+v.y*si;};
        std::vector<Panel> panels;
        panels.reserve(loads.size());
        for(int i=0;i<nx;++i)for(int j=0;j<nz;++j){
            const int k=i*(nz+1)+j;
            const auto& a=nodes[k];const auto& b=nodes[k+nz+1];
            const auto& c=nodes[k+1];const auto& d=nodes[k+nz+2];
            Panel p{a.x,b.x,z(a),z(b),z(c),z(d),loads[i*nz+j]};
            if(c.x!=a.x||d.x!=b.x||!(a.x<b.x&&p.front0<p.back0&&p.front1<p.back1)||
               !std::isfinite(p.area())||!std::isfinite(p.force))
                throw std::invalid_argument("folded pressure panel");
            panels.push_back(p);
        }
        return panels;
    }
    void bind(const FlowStudy& study,std::span<const Panel> panels){
        const auto& body=study.wallGrid();
        const auto origin=body.point(0,0,0);
        const double h=body.spacing(),step=.25*h;
        const double x0=origin.x-.5*h,z0=origin.z-.5*h;
        const int width=4*body.count(0),depth=4*body.count(2);
        struct Pair {int top=-1,bottom=-1;};
        std::vector<Pair> pairs(std::size_t(width)*depth);
        for(int i=0;i<body.wallCount();++i){
            auto wall=body.wall(i);
            if(wall.normal.y==0)continue;
            int u=int(std::round((wall.centre.x-origin.x)/h))*4;
            int v=int(std::round((wall.centre.z-origin.z)/h))*4;
            const auto& footprint=study.footprint(i);
            for(int k=0;k<16;++k){
                if(!footprint[k].nearTag||!footprint[k].farTag)continue;
                auto& pair=pairs.at(std::size_t(v+k/4)*width+u+k%4);
                int& slot=wall.normal.y<0?pair.top:pair.bottom;
                // Distinct selected solids in one column have no unique
                // counterpart in a single sheet. Exclude all such samples.
                slot=slot==-1?i:-2;
            }
        }
        std::vector<Tap> taps;
        double available=0.,ambiguous=0.;
        for(auto p:pairs){
            if(p.top>=0&&p.bottom>=0)available+=step*step;
            if(p.top==-2||p.bottom==-2)ambiguous+=step*step;
        }
        auto start=[&](double v,double base,int size){
            return int(std::clamp(std::floor((v-base)/step),0.,double(size)));
        };
        for(int n=0;n<int(panels.size());++n){
            auto p=panels[n];
            if(!(p.x0<p.x1&&p.front0<p.back0&&p.front1<p.back1&&p.area()>0.)||
               !std::isfinite(p.area())||!std::isfinite(p.force/p.area()))
                throw std::invalid_argument("invalid pressure panel");
            int i0=start(p.x0,x0,width),i1=std::min(width,start(p.x1,x0,width)+1);
            int j0=start(std::min(p.front0,p.front1),z0,depth);
            int j1=std::min(depth,start(std::max(p.back0,p.back1),z0,depth)+1);
            double sum=0.;
            for(int j=j0;j<j1;++j)for(int i=i0;i<i1;++i){
                auto q=pairs[std::size_t(j)*width+i];
                if(q.top<0||q.bottom<0)continue;
                double x=x0+i*step,z=z0+j*step;
                double area=p.overlap(x,x+step,z,z+step);
                if(area<1.e-12*step*step)continue;
                sum+=area;
                taps.push_back({q.top,q.bottom,n,x+.5*step,z+.5*step,area,p.force*(area/p.area())});
            }
            if(sum>p.area()+1.e-8)throw std::runtime_error("panel coverage overflow");
        }
        taps_=std::move(taps);count_=int(panels.size());walls_=body.wallCount();
        inverseArea_=1./(h*h);available_=available;ambiguous_=ambiguous;
    }
    // Wall output is already integrated over an entire h x h face.
    template<class F>void visit(std::span<const V> wallForces,F emit)const{
        if(wallForces.size()!=std::size_t(walls_))throw std::invalid_argument("pressure field size");
        for(auto& t:taps_){
            double delta=(wallForces[t.lower].y+wallForces[t.upper].y)*inverseArea_;
            emit(t,Load{t.area,delta*t.area,t.lattice});
        }
    }
    void integrate(std::span<const V> forces,std::span<Load> panelLoads)const{
        if(panelLoads.size()!=std::size_t(count_))throw std::invalid_argument("pressure panel count");
        std::fill(panelLoads.begin(),panelLoads.end(),Load{});
        visit(forces,[&](const Tap& t,const Load& add){panelLoads[t.panel]+=add;});
    }
    double available()const{return available_;}
    double ambiguous()const{return ambiguous_;}
    std::span<const Tap> taps()const{return taps_;}
    std::size_t size()const{return taps_.size();}
private:
    int count_{},walls_{};
    std::vector<Tap> taps_;
    double inverseArea_{},available_{},ambiguous_{};
};
}
