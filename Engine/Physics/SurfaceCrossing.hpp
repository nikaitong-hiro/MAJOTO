#pragma once
#include "Core/Math.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <utility>
#include <vector>

namespace ge::physics {
// Discrete-pose mesh diagnostics in a common model space (metres).
// Strict transverse crossings only. No claim about inter-sample collision.
class SurfaceCrossing {
public:
    using V=math::Vec3;
    struct Triangle { V a,b,c; };
    struct Segment { V a,b; };
    struct Hit { double distance; size_t face; };
private:
    static bool finite(V v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
    static double component(V v,int axis){return axis==0?v.x:axis==1?v.y:v.z;}
    struct Bounds {
        V lo,hi;
        void add(V p){
            lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
            hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
        }
        explicit Bounds(Triangle f):lo(f.a),hi(f.a){add(f.b);add(f.c);}
        bool overlaps(const Bounds& b)const{
            return lo.x<=b.hi.x&&hi.x>=b.lo.x&&lo.y<=b.hi.y&&hi.y>=b.lo.y&&lo.z<=b.hi.z&&hi.z>=b.lo.z;
        }
        bool intersects(V p,V d,double near,double far)const{
            for(int i=0;i<3;++i){
                const auto a=component(lo-p,i),b=component(hi-p,i),v=component(d,i);
                if(v==0.){if(a>0||b<0)return false;continue;}
                double f=a/v,l=b/v;
                if(f>l)std::swap(f,l);
                near=std::max(near,f);far=std::min(far,l);
                if(far<near)return false;
            }
            return true;
        }
    };
    struct Node {Bounds box;size_t first,last,left=0,right=0;};
    std::vector<Node> nodes;
    std::vector<size_t> order;
    std::vector<Triangle> faces;
    size_t build(size_t first,size_t last){
        Bounds b(faces[order[first]]);
        for(size_t i=first+1;i<last;++i){
            const auto& t=faces[order[i]];b.add(t.a);b.add(t.b);b.add(t.c);
        }
        auto root=nodes.size();nodes.push_back({b,first,last});
        if(last-first>6){
            const auto w=b.hi-b.lo;
            const int axis=w.x>w.y?(w.x>w.z?0:2):(w.y>w.z?1:2);
            auto centre=[&](size_t i){const auto& t=faces[i];return component(t.a+t.b+t.c,axis);};
            auto mid=first+(last-first)/2;
            std::nth_element(order.begin()+first,order.begin()+mid,order.begin()+last,
                [&](size_t i,size_t j){return centre(i)<centre(j);});
            auto a=build(first,mid),c=build(mid,last);
            nodes[root].left=a;nodes[root].right=c;
        }
        return root;
    }
    template<class Fn> void visit(size_t id,const Triangle& q,Bounds b,Fn& fn)const{
        const auto& n=nodes[id];if(!b.overlaps(n.box))return;
        if(n.left){visit(n.left,q,b,fn);visit(n.right,q,b,fn);return;}
        for(auto j=n.first;j<n.last;++j){
            auto i=order[j];
            if(auto hit=intersection(q,faces[i]))fn(i,*hit);
        }
    }
    void cast(size_t id,V p,V d,double near,Hit& best)const{
        const auto& n=nodes[id];if(!n.box.intersects(p,d,near,best.distance))return;
        if(n.left){cast(n.left,p,d,near,best);cast(n.right,p,d,near,best);return;}
        for(auto j=n.first;j<n.last;++j){
            const auto i=order[j];
            const auto& t=faces[i];
            V a=t.b-t.a,b=t.c-t.a,s=p-t.a,h=cross(d,b);
            const double det=dot(a,h);
            if(std::abs(det)<1.e-16)continue;
            const double u=dot(s,h)/det;
            if(u< -1.e-10||u>1.+1.e-10)continue;
            V r=cross(s,a);
            const double v=dot(d,r)/det;
            if(v< -1.e-10||u+v>1.+1.e-10)continue;
            const double distance=dot(b,r)/det;
            if(distance>=near&&distance<best.distance)best={distance,i};
        }
    }
    // Clip a triangle to a plane. Requiring both signs excludes a shared
    // edge but retains a transverse crossing going through a single vertex.
    static std::optional<Segment> slice(Triangle t,V o,V n,double eps){
        V p[]={t.a,t.b,t.c};
        double d[]={dot(t.a-o,n),dot(t.b-o,n),dot(t.c-o,n)};
        if(std::min({d[0],d[1],d[2]})>=-eps||std::max({d[0],d[1],d[2]})<=eps)return {};
        V ends[3];int count=0;
        for(int i=0;i<3;++i){
            int j=(i+1)%3;
            if(d[i]==0.)ends[count++]=p[i];
            else if((d[i]<0&&d[j]>0)||(d[i]>0&&d[j]<0))
                ends[count++]=p[i]+(p[j]-p[i])*(d[i]/(d[i]-d[j]));
        }
        if(count!=2)return {};
        return Segment{ends[0],ends[1]};
    }
public:
    static std::optional<Segment> intersection(Triangle a,Triangle b,double eps=1.e-8){
        if(!(eps>0.)||!std::isfinite(eps))throw std::invalid_argument("bad crossing tolerance");
        if(!Bounds(a).overlaps(Bounds(b)))return {};
        auto an=cross(a.b-a.a,a.c-a.a),bn=cross(b.b-b.a,b.c-b.a);
        const double al=math::length(an),bl=math::length(bn);
        if(!(al>eps*eps&&bl>eps*eps))return {};
        an=an*(1./al);bn=bn*(1./bl);
        auto segment=slice(a,b.a,bn,eps);if(!segment)return {};
        auto other=slice(b,a.a,an,eps);if(!other)return {};
        auto dir=cross(an,bn);double len=math::length(dir);if(!(len>1.e-12))return {};
        dir=dir*(1./len);
        const auto origin=segment->a;
        auto param=[&](V p){return dot(p-origin,dir);};
        auto interval=[&](Segment s){
            double x=param(s.a),y=param(s.b);return std::pair{std::min(x,y),std::max(x,y)};
        };
        auto [l,r]=interval(*segment);auto [m,n]=interval(*other);
        auto low=std::max(l,m),high=std::min(r,n);
        if(!(high-low>eps))return {};
        return Segment{origin+dir*low,origin+dir*high};
    }
    explicit SurfaceCrossing(std::vector<Triangle> input):faces(std::move(input)){
        for(auto& t:faces)if(!finite(t.a)||!finite(t.b)||!finite(t.c))
            throw std::invalid_argument("nonfinite mesh");
        order.resize(faces.size());std::iota(order.begin(),order.end(),size_t{});
        if(!order.empty())build(0,order.size());
    }
    // Same topology after a rigid/deformed update. Preserve face numbering.
    void refit(std::span<const Triangle> input){
        if(input.size()!=faces.size())throw std::invalid_argument("topology changed");
        for(auto& t:input)if(!finite(t.a)||!finite(t.b)||!finite(t.c))
            throw std::invalid_argument("nonfinite update");
        std::copy(input.begin(),input.end(),faces.begin());
        for(auto i=nodes.size();i>0;--i){
            auto& n=nodes[i-1];
            if(n.left){
                n.box=nodes[n.left].box;n.box.add(nodes[n.right].box.lo);n.box.add(nodes[n.right].box.hi);
            }else{
                n.box=Bounds(faces[order[n.first]]);
                for(auto j=n.first+1;j<n.last;++j){
                    auto& t=faces[order[j]];n.box.add(t.a);n.box.add(t.b);n.box.add(t.c);
                }
            }
        }
    }
    template<class Fn> void crossings(const Triangle& q,Fn&& fn)const{
        if(!finite(q.a)||!finite(q.b)||!finite(q.c))throw std::invalid_argument("nonfinite query");
        if(!nodes.empty())visit(0,q,Bounds(q),fn);
    }
    // Two-sided visibility. Inclusive near, exclusive far, both in metres.
    std::optional<Hit> ray(V origin,V direction,double near,double far)const{
        auto d=math::unit(direction);
        if(!d||!finite(*d)||!finite(origin)||!std::isfinite(near)||!std::isfinite(far)||near<0||far<=near)
            throw std::invalid_argument("invalid visibility ray");
        Hit hit{far,0};if(!nodes.empty())cast(0,origin,*d,near,hit);
        if(hit.distance>=far)return {};
        return hit;
    }
};
}
