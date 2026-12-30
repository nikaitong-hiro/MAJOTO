#include "Physics/SurfaceCrossing.hpp"
#include <iostream>
#include <random>
#include <limits>
using Mesh=ge::physics::SurfaceCrossing;
using T=Mesh::Triangle;
using V=Mesh::V;
void check(bool ok){if(!ok)throw std::runtime_error("surface crossing invariant");}
int main()try{
    const T a{{0,0,0},{1,0,0},{0,1,0}};
    const T b{{.25,0,-1},{.25,.5,1},{.25,1,-1}};
    auto span=[](T p,T q){
        auto hit=Mesh::intersection(p,q);check(bool(hit));
        auto [l,r]=*hit;if(l.y>r.y)std::swap(l,r);
        check(length(l-V{.25,.25,0})<1.e-10&&length(r-V{.25,.75,0})<1.e-10);
    };
    span(a,b);span(b,a);span({a.c,a.b,a.a},b);
    check(!Mesh::intersection(a,a));
    check(!Mesh::intersection(a,{a.a,a.b,{0,0,1}}));
    check(!Mesh::intersection(a,{a.a,a.a,a.b}));
    check(!Mesh::intersection(a,{{0,0,-1},{0,0,1},{-1,-1,0}}));
    check(Mesh::intersection(a,{{.2,.2,0},{.2,.7,1},{.2,.7,-1}}).has_value());
    auto moved=[](T t,V d){return T{t.a+d,t.b+d,t.c+d};};
    std::vector<T> layers;
    for(int i=0;i<25;++i)layers.push_back(moved(a,{0,0,double(i)}));
    Mesh tree(layers);
    check(tree.ray({.2,.2,-1},{0,0,3},0,12)->face==0);
    check(tree.ray({.2,.2,25},{0,0,-1},0,12)->face==24);
    check(!tree.ray({.2,.2,-1},{0,0,1},0,1));
    check(!tree.ray({.9,.9,-1},{0,0,1},0,12));
    check(tree.ray({.2,.2,0},{0,0,1},.0001,10)->face==1);
    std::reverse(layers.begin(),layers.end());tree.refit(layers);
    check(tree.ray({.2,.2,0},{0,0,1},.0001,10)->face==23);
    int invalid=0;
    try{tree.ray({},{},0,1);}catch(const std::invalid_argument&){++invalid;}
    try{tree.refit({});}catch(const std::invalid_argument&){++invalid;}
    auto bad=layers;bad.front().a.x=std::numeric_limits<double>::infinity();
    try{tree.refit(bad);}catch(const std::invalid_argument&){++invalid;}
    check(invalid==3);
    std::mt19937 rng(318);
    auto p=[&](){auto r=[&](){return double(rng()%10001)*.0001;};return V{r(),r(),r()};};
    std::vector<T> random;
    for(int i=0;i<100;++i)random.push_back({p(),p(),p()});
    Mesh samples(random);
    int total=0;
    for(int i=0;i<100;++i){
        T q{p(),p(),p()};
        bool seen[100]{};
        samples.crossings(q,[&](size_t j,Mesh::Segment s){
            check(!seen[j]);seen[j]=true;++total;
            auto other=Mesh::intersection(random[j],q);check(bool(other));
            check(length(s.a-other->b)<1.e-7&&length(s.b-other->a)<1.e-7);
        });
        for(int j=0;j<100;++j)check(seen[j]==Mesh::intersection(q,random[j]).has_value());
    }
    check(total>100);
    std::cout<<"PASS strict crossings, endpoints, occlusion, refit, "<<total<<" hits over 10000 candidate pairs\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
