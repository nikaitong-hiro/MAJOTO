#include "Renderer/Fibre.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace ge::render {
namespace {
using math::Vec3;
using math::dot;
using math::cross;
using Index=std::uint32_t;
struct Axis {
    Vec3 unit{};
    double a{},b{};
};
struct Fragment {
    Index v[3]{};
    Axis u{},w{};
    double area{};
};
// Derivatives of position along constant V and constant U respectively.
// Keep coefficients as well as the unit direction for deformation at runtime.
Axis axis(Vec3 e,Vec3 f,double a,double b){
    auto t=e*a+f*b;
    const auto d=dot(t,t);
    if(!(d>1.e-34)||!std::isfinite(d))return {};
    const auto scale=1./std::sqrt(d);
    return {t*scale,a*scale,b*scale};
}
}
FibreMap fibre_map(std::span<const CoverVertex> geometry,std::span<const Index> indices,
                   Vec3 rootToTip,std::span<const Index> protectedVertices){
    auto up=math::unit(rootToTip);
    if(!up||!std::isfinite(dot(*up,*up))||indices.size()%3||geometry.size()>0x7fffffffu||
       indices.size()>0x7fffffffu)throw std::invalid_argument("fibre map input");
    const auto count=geometry.size();
    std::vector<Index> parent(count);
    std::iota(parent.begin(),parent.end(),0u);
    const auto find=[&](Index i){
        while(i!=parent[i]){parent[i]=parent[parent[i]];i=parent[i];}
        return i;
    };
    std::vector<unsigned char> skip(count);
    for(auto i:protectedVertices){
        if(i>=count)throw std::out_of_range("protected fibre vertex");
        skip[i]=1;
    }
    for(auto i:indices){
        if(i>=count)throw std::out_of_range("fibre vertex");
        auto& v=geometry[i];
        if(!std::isfinite(v.u)||!std::isfinite(v.v)||!std::isfinite(dot(v.position,v.position)))
            throw std::invalid_argument("nonfinite fibre vertex");
    }
    std::vector<Fragment> valid;
    valid.reserve(indices.size()/3);
    for(std::size_t i=0;i<indices.size();i+=3){
        auto a=indices[i],b=indices[i+1],c=indices[i+2];
        auto& p=geometry[a];auto& q=geometry[b];auto& r=geometry[c];
        auto e=q.position-p.position,f=r.position-p.position;
        const double area=math::length(cross(e,f));
        const double du=q.u-p.u,dv=q.v-p.v,mu=r.u-p.u,mv=r.v-p.v;
        const double det=du*mv-dv*mu;
        if(!(area>1.e-15)||!std::isfinite(area)||!(std::abs(det)>1.e-14))continue;
        auto u=axis(e,f,mv,-dv),w=axis(e,f,-mu,du);
        if(dot(u.unit,u.unit)<.5||dot(w.unit,w.unit)<.5)continue;
        const auto root=find(a);
        parent[find(b)]=root;parent[find(c)]=root;
        valid.push_back({{a,b,c},u,w,area});
    }
    // Reversals on mirrored charts have identical physical orientation.
    std::vector<double> score(count);
    for(auto& tri:valid){
        score[find(tri.v[0])]+=tri.area*(std::abs(dot(tri.u.unit,*up))-std::abs(dot(tri.w.unit,*up)));
    }
    struct Term {Index centre,neighbour;double coefficient;};
    std::vector<Term> terms;
    terms.reserve(6*valid.size());
    std::vector<Vec3> mean(count);
    for(auto& tri:valid){
        const auto& t=score[find(tri.v[0])]>0.?tri.u:tri.w;
        const std::array<double,3> k{-t.a-t.b,t.a,t.b};
        for(auto id:tri.v){
            if(skip[id])continue;
            // Consistent up-facing sign except across horizontal bends, where
            // the directions already accumulated provide the reference.
            const double vertical=dot(t.unit,*up);
            const bool flip=std::abs(vertical)>.12?vertical<0.:dot(t.unit,mean[id])<0.;
            const double weight=flip?-tri.area:tri.area;
            mean[id]=mean[id]+t.unit*weight;
            for(int j=0;j<3;++j)if(tri.v[j]!=id)
                terms.push_back({id,tri.v[j],k[j]*weight});
        }
    }
    std::sort(terms.begin(),terms.end(),[](const Term& a,const Term& b){
        return a.centre!=b.centre?a.centre<b.centre:a.neighbour<b.neighbour;
    });
    FibreMap out;
    for(std::size_t i=0;i<terms.size();){
        const auto id=terms[i].centre;
        const auto start=Index(out.edges.size());
        const double norm=math::length(mean[id]);
        while(i<terms.size()&&terms[i].centre==id){
            const auto n=terms[i].neighbour;
            double value=0.;
            do{value+=terms[i++].coefficient;}
            while(i<terms.size()&&terms[i].centre==id&&terms[i].neighbour==n);
            if(norm>1.e-15&&std::abs(value)>norm*1.e-8)
                out.edges.push_back({n,float(value/norm)});
        }
        if(out.edges.size()!=start)out.rows.push_back({id,start,Index(out.edges.size()),score[find(id)]>0.});
    }
    return out;
}

float pack_fibre(math::Vec3 t) noexcept {
    const double d=dot(t,t);
    if(!(d>1.e-12)||!std::isfinite(d))return 0.f;
    const double q=127./std::sqrt(d);
    auto channel=[&](double v){return unsigned(128.5+q*v);};
    return float(channel(t.x)|(channel(t.y)<<8)|(channel(t.z)<<16));
}
}
