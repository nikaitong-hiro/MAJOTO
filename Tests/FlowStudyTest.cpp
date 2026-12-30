#include "Physics/FlowStudy.hpp"
#include <iostream>
using Study=ge::physics::FlowStudy;
using V=Study::V;
void check(bool ok){if(!ok)throw std::runtime_error("flow study invariant");}
int main(){
    V pts[]={{-1.2,-1.2,-1.2},{1.2,-1.2,-1.2},{1.2,1.2,-1.2},{-1.2,1.2,-1.2},
             {-1.2,-1.2,1.2},{1.2,-1.2,1.2},{1.2,1.2,1.2},{-1.2,1.2,1.2}};
    unsigned ix[]={0,2,1,0,3,2,4,5,6,4,6,7,0,1,5,0,5,4,1,2,6,1,6,5,2,3,7,2,7,6,3,0,4,3,4,7};
    V wind{0,0,8};
    Study::Domain d{32,24,44,.5,6};
    Study a(d,pts,ix,wind),b(d,pts,ix,wind,ge::physics::FlowBox::Execution::serial);
    check(a.grid().solidCount()==216&&a.grid().wallCount()==216&&a.grid().blocked({0,6,0}));
    check(!a.grid().blocked({0,6,3}));
    float pa[8],ref[8];
    for(int step=0;step<10;++step){
        auto r=a.step(wind,1.225,1./48.);
        b.step(wind,1.225,1./48.);
        a.surface(pa);b.surface(ref);
        for(int i=0;i<8;++i)check(std::abs(pa[i]-ref[i])<.05);
        check(r.minPa<0&&r.maxPa>0&&a.grid().wallLeak()<1.e-6);
    }
    std::vector<Study::Sample> line;
    a.trace({0,0,0},line);check(line.empty());
    a.trace({2,0,-9},line);check(line.size()>50);
    double last=-1;
    for(auto s:line){
        check(!a.grid().blocked(s.point+V{0,6,0})&&s.seconds>last&&s.speed>0);last=s.seconds;
    }
    // Reopening the front leaves the cavity connected to the surrounding gas.
    Study open(d,pts,std::span(ix).subspan(6),wind);
    check(!open.grid().blocked({0,6,0}));
    // With a nested grid, wall loads and their moments must account for
    // the full pressure report even when several transport substeps run.
    d.local=true;
    std::array<unsigned char,12> tags{};tags.fill(5);
    V normals[8];
    for(int i=0;i<8;++i)normals[i]={0.,pts[i].y<0?-1.:1.,0.};
    Study local(d,pts,ix,wind,ge::physics::FlowBox::Execution::automatic,tags,normals);
    const auto& wall=local.wallGrid();
    check(wall.spacing()==.25&&local.activeCells()>32*24*44);
    check(local.grid().wallCount()==0&&wall.solidCount()==1000&&wall.wallCount()==600);
    check(&local.field({0,6,0})==&wall&& &local.field({0,6,-10})==&local.grid());
    std::vector<V> loads(wall.wallCount());
    for(int t=0;t<6;++t){
        auto report=local.step(wind,1.225,1./24,28,loads);
        V force{},moment{};
        double area=0;
        for(int i=0;i<wall.wallCount();++i){
            for(auto count:local.coverage(i))area+=count*.25*.25/16.;
            auto face=wall.wall(i);
            force=force+loads[i];
            moment=moment+cross(face.centre-V{0,6,0},loads[i]);
        }
        check(area==2.*2.375*2.375);
        check(length(force-report.pressureForce)<1.e-6&&length(moment-report.pressureMoment)<1.e-6);
        check(wall.wallLeak()<1.e-6&&local.seamError()<1.e-5);
        local.surface(pa);
        for(float p:pa)check(std::isfinite(p));
    }
    local.trace({0,0,-10},line);
    for(auto s:line)check(!local.field(s.point+V{0,6,0}).blocked(s.point+V{0,6,0}));
    check(line.size()>15);
    std::cout<<"nested solid volume, pressure impulse, moments, tags, seam and trace OK\n";
    d.local=false;
    // Different tags on the same solid. A non-wing bottom hides half the
    // underside. Matching only the smaller of two face areas is insufficient.
    auto inspect=[&](Study& body){
        std::array<int,4> counts{};
        auto& g=body.wallGrid();
        for(int i=0;i<g.wallCount();++i){
            const bool top=g.wall(i).normal.y<0;
            for(auto s:body.footprint(i)){
                if(!s.nearTag&&!s.farTag)continue;
                auto above=top?s.nearTag:s.farTag;
                auto below=top?s.farTag:s.nearTag;
                check(above<=1&&(!below||below==2));
                ++counts[above+(below?2:0)];
            }
        }
        return counts;
    };
    std::array<unsigned char,12> masks{};
    masks[4]=2;masks[8]=1;masks[9]=1;
    Study half(d,pts,ix,wind,ge::physics::FlowBox::Execution::serial,masks);
    const auto split=inspect(half);
    check(split[1]>0&&split[2]==0&&split[3]>0&&split[1]+split[3]==2*20*20);
    // Two vertically aligned solids with a fluid gap must not share tags.
    std::vector<V> stack;
    std::vector<unsigned> faces;
    std::vector<unsigned char> group;
    for(int j=0;j<2;++j){
        for(auto p:pts)stack.push_back(p+V{0.,j?2.:-2.,0.});
        for(auto k:ix)faces.push_back(k+8*j);
        group.insert(group.end(),12,j?1:2);
    }
    Study pair(d,stack,faces,wind,ge::physics::FlowBox::Execution::serial,group);
    int separate=0;
    for(int i=0;i<pair.wallGrid().wallCount();++i)for(auto s:pair.footprint(i)){
        check(s.nearTag==s.farTag);
        if(s.nearTag)++separate;
    }
    check(separate==4*20*20);
    std::cout<<"matched and one-sided pressure columns, separate solid intervals OK\n";
    // A sub-cell chord running diagonally across cell corners must not
    // disappear where a point sampler would step past a tiny overlap.
    d.clipFaces=true;
    V foil[]={{-2.,0.,-2.},{2.,0.,2.},{2.,0.,2.001},{-2.,0.,-1.999}};
    unsigned forward[]={0,1,2,2,3,0},backward[]={3,2,1,1,0,3};
    Study sliver(d,foil,forward,wind),reversed(d,foil,backward,wind);
    check(sliver.grid().solidCount()==16&&reversed.grid().solidCount()==16);
    for(int i=0;i<8;++i){
        V p={-1.75+i*.5,6.25,-1.75+i*.5};
        for(auto shift:{V{},V{0,0,.5}}){
            check(sliver.grid().blocked(p+shift)&&reversed.grid().blocked(p+shift));
            check(!sliver.grid().blocked(p+shift-V{0,.5,0}));
        }
    }
    Study clipped(d,pts,ix,wind);
    check(clipped.grid().solidCount()==216&&clipped.grid().wallCount()==216);
    std::cout<<"clipped sliver 16 cells, diagonal, re-triangulation and flat seam OK\n";
    int rejects=0;
    try{a.surface(std::span(pa).first(1));}catch(const std::invalid_argument&){++rejects;}
    try{Study invalid(d,pts,std::span(ix).subspan(1),wind);}catch(const std::invalid_argument&){++rejects;}
    ix[0]=8;
    try{Study invalid(d,pts,ix,wind);}catch(const std::invalid_argument&){++rejects;}
    pts[0].x=8;
    try{Study invalid(d,pts,ix,wind);}catch(const std::invalid_argument&){++rejects;}
    check(rejects==4);
    std::cout<<"sealed and open body, serial pressure, solid exclusion, invalid inputs OK\n";
}
