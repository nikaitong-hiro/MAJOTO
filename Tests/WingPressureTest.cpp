#include "Physics/WingPressure.hpp"
#include "Physics/VortexLattice.hpp"
#include <iostream>
using Study=ge::physics::FlowStudy;
using Match=ge::physics::WingPressure;
using V=Match::V;
void check(bool ok){if(!ok)throw std::runtime_error("common wing pressure check");}
void near(double a,double b){if(!(std::abs(a-b)<1.e-8)){
    std::cerr<<a<<" vs "<<b<<"\n";check(false);
}}
int main(){
    Match::Panel swept{-1,1,-1,0,0,1,50.};
    near(swept.overlap(-3,3,-5,5),2.);
    near(swept.overlap(-1,0,-1,0),.75);
    near(swept.overlap(0,1,-1,0),.25);
    near(swept.overlap(-1,1,0,1),1.);
    near(swept.overlap(1,2,0,1),0.);
    Match::Panel taper{-.97,.81,-.98,-.36,.91,.38,-43.};
    V pts[]={{-1,-.3,-1},{1,-.3,-1},{1,.3,-1},{-1,.3,-1},
             {-1,-.3,1},{1,-.3,1},{1,.3,1},{-1,.3,1}};
    unsigned ix[]={0,2,1,0,3,2,4,5,6,4,6,7,0,1,5,0,5,4,1,2,6,1,6,5,2,3,7,2,7,6,3,0,4,3,4,7};
    constexpr auto serial=ge::physics::FlowBox::Execution::serial;
    const V wind{0,0,16};
    Study::Domain domain{32,24,44,.5,6};
    std::array<unsigned char,12> tags{};tags.fill(1);
    Match match;
    std::vector<V> nodes;
    for(int i=0;i<=8;++i)for(int j=0;j<=4;++j)nodes.push_back({.25*i-1.,0.,.5*j-1.});
    auto model=ge::physics::VortexLattice::solve(nodes,8,4,16.,1.225,.1);
    auto surface=Match::project(nodes,model.panelLift,8,4,.1);
    check(surface.size()==32);
    for(bool local:{false,true})for(bool clipping:{false,true}){
        domain.local=local;domain.clipFaces=clipping;
        Study study(domain,pts,ix,wind,serial,tags);
        const auto& grid=study.wallGrid();
        match.bind(study,surface);
        near(match.available(),4.);near(match.ambiguous(),0.);
        std::vector<V> forces(grid.wallCount());
        auto impose=[&](double shift){
            for(int i=0;i<grid.wallCount();++i){
                const auto n=grid.wall(i).normal;
                forces[i]=n*((shift+(n.y>0.?90.:15.))*grid.spacing()*grid.spacing());
            }
        };
        for(double shift:{0.,-17.,1.e6}){
            impose(shift);
            std::array<Match::Load,32> data{};
            match.integrate(forces,data);
            Match::Load total;
            for(int i=0;i<32;++i){
                near(data[i].area,surface[i].area());near(data[i].lattice,model.panelLift[i]);
                near(data[i].tunnel,75.*data[i].area);
                total+=data[i];
            }
            near(total.lattice,model.lift);near(total.tunnel,300.*std::cos(.1));
        }
        for(auto panel:{swept,taper,Match::Panel{-2.,2.,-2.,-2.,2.,2.,160.}}){
            match.bind(study,std::span(&panel,1));
            Match::Load load;
            match.integrate(forces,std::span(&load,1));
            double area=std::min(4.,panel.area());
            near(load.area,area);near(load.tunnel,75.*area);
            near(load.lattice,panel.force*area/panel.area());
        }
        // A known lateral gradient distinguishes the two halves.
        for(int i=0;i<grid.wallCount();++i){
            auto wall=grid.wall(i);
            double dp=wall.centre.x>0?8.:-2.;
            forces[i]=wall.normal*((wall.normal.y>0?dp:0.)*grid.spacing()*grid.spacing());
        }
        match.bind(study,std::span(&swept,1));
        Match::Load value;match.integrate(forces,std::span(&value,1));
        near(value.tunnel,6.);
        std::cout<<"dx "<<grid.spacing()<<" clip "<<clipping<<" shift-invariant, pitch, gradient, partial coverage OK\n";
    }
    tags[4]=tags[5]=0;
    Study one(domain,pts,ix,wind,serial,tags);
    match.bind(one,surface);near(match.available(),0.);check(!match.size());
    std::vector<V> stack;
    std::vector<unsigned> faces;
    std::vector<unsigned char> group;
    for(int j=0;j<2;++j){
        for(auto p:pts)stack.push_back(p+V{0.,j?1.:-1.,0.});
        for(auto k:ix)faces.push_back(k+8*j);
        group.insert(group.end(),12,1);
    }
    Study many(domain,stack,faces,wind,serial,group);
    match.bind(many,surface);
    near(match.ambiguous(),4.);near(match.available(),0.);check(!match.size());
    int bad=0;
    try{match.integrate({},{});}catch(const std::invalid_argument&){++bad;}
    try{Match::project(nodes,model.panelLift,8,4,3.14);}catch(const std::invalid_argument&){++bad;}
    try{Match::project(nodes,model.panelLift,8,5,0.);}catch(const std::invalid_argument&){++bad;}
    try{surface[0].front0=surface[0].back0;match.bind(many,surface);}catch(const std::invalid_argument&){++bad;}
    check(bad==4);
    std::cout<<"PASS conservative projection, one-sided and stacked exclusions, invalid inputs\n";
}
