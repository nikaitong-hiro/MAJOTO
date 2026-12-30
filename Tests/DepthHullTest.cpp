#include "Physics/DepthHull.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
using H=ge::physics::DepthHull;
using P=H::P;
void expect(bool good,const char* reason){if(!good)throw std::runtime_error(reason);}
void box(H& h,P lo,P hi,bool reverse=false){
    for(int axis=0;axis<3;axis++)for(int side:{0,1}){
        int b=(axis+1)%3,c=(axis+2)%3;
        auto point=[&](bool u,bool v){
            P p=lo;
            if(side)p[axis]=hi[axis];
            if(u)p[b]=hi[b];
            if(v)p[c]=hi[c];
            return p;
        };
        auto a=point(false,false),d=point(true,true);
        if(reverse)std::swap(a,d);
        h.add(a,d,point(true,false));h.add(d,a,point(false,true));
    }
}
template<class T>void reject(T call){
    try{call();}catch(const std::invalid_argument&){return;}
    throw std::runtime_error("accepted invalid depth input");
}
static int referenceSeal(H::Mask& body,H::I size){
    const auto [nx,ny,nz]=size;
    for(int n:size)if(n<1||n>2048)throw std::invalid_argument("seal axis");
    if(size_t(nx)*ny*nz!=body.size()||body.size()>4'194'304)throw std::invalid_argument("seal mask");
    H::Mask visited(body.size());
    std::vector<int> queue;queue.reserve(body.size());
    auto visit=[&](int i){if(!body[i]&&!visited[i]){visited[i]=1;queue.push_back(i);}};
    int plane=nx*ny;
    for(int z=0;z<nz;z++)for(int y=0;y<ny;y++)for(int x=0;x<nx;x++)
        if(!x||!z||x==nx-1||y==ny-1||z==nz-1)visit((z*ny+y)*nx+x);
    for(size_t j=0;j<queue.size();j++){
        int i=queue[j],x=i%nx,y=i/nx%ny,z=i/plane;
        if(x)visit(i-1);
        if(x+1<nx)visit(i+1);
        if(y)visit(i-nx);
        if(y+1<ny)visit(i+nx);
        if(z)visit(i-plane);
        if(z+1<nz)visit(i+plane);
    }
    int filled=0;
    for(size_t i=0;i<body.size();i++)if(!visited[i]&&!body[i]){body[i]=1;filled++;}
    return filled;
}
void compareExterior(){
    std::uint32_t state=5921;
    int checked=0;
    auto compare=[&](H::Mask m,H::I d){
        auto copy=m;
        const int count=referenceSeal(copy,d);
        expect(H::seal(m,d)==count&&m==copy,"exterior connectivity mismatch");
        ++checked;
    };
    for(auto d:{H::I{1,1,1},H::I{1,20,3},H::I{31,1,11},H::I{128,2,1},H::I{2048,4,5},
                H::I{3,3,3},H::I{23,13,19},H::I{64,40,120}}){
        for(unsigned density:{0,1,8,45,67,95,100}){
            H::Mask body(d[0]*d[1]*d[2]);
            for(auto& x:body){
                state=1664525u*state+1013904223u;
                x=state%100<density?std::uint8_t(1+(state>>16)%254):0;
            }
            compare(body,d);
        }
    }
    for(int w:{15,16,17,31,32,47,63,64,65}){
        for(unsigned density:{0,12,42,70,100}){
            H::Mask body(w*27*43);
            for(auto& cell:body){
                state=1664525u*state+1013904223u;
                cell=state%100<density?std::uint8_t(1+(state>>16)%255):0;
            }
            compare(body,{w,27,43});
        }
        H::Mask floor(w*27*43,255);
        for(int x=1;x<w-1;x++)floor[w*27+x]=0;
        compare(floor,{w,27,43});
        floor[w*27+w-1]=0;
        compare(floor,{w,27,43});
    }
    for(int bits=0;bits<256;++bits){
        H::Mask m(5*5*5,1);
        for(int i=0;i<8;i++)m[31+i%2+5*(i/2%2)+25*(i/4)]=std::uint8_t((bits>>i)&1);
        m[26]=0; // reaches only the floor
        if(bits&2)m[30]=0;
        compare(m,{5,5,5});
    }
    std::cout<<"PASS "<<checked<<" run floods compared to six-neighbour reference\n";
}
int main()try{
    compareExterior();
    H::Grid g{{14,10,12},{-3.,0.,-3.},.5,6};
    H hull(g);
    P a{-1.,.5,-1.5},b{1.5,1.5,1.};
    box(hull,a,b);
    auto bits=hull.measure();
    int n=0;
    for(int z=0;z<12;z++)for(int y=0;y<10;y++)for(int x=0;x<14;x++){
        const bool target=x>=4&&x<9&&y>=1&&y<3&&z>=3&&z<8;
        expect(target==bool(bits[(z*10+y)*14+x]),"translated block");
        n+=target;
    }
    box(hull,a,b,true);hull.add(a,a,b);
    expect(n==50&&hull.measure()==bits,"duplicate or degenerate triangle");
    for(int k=0;k<3;k++){
        H wire({{12,12,12},{0.,0.,0.},1.,10});
        P u{4.7,4.7,4.7},v{5.3,5.3,5.3};u[k]=2;v[k]=10;
        box(wire,u,v);
        auto raw=wire.measure(),thin=wire.measure(.25,k);
        expect(std::count(raw.begin(),raw.end(),1)==0&&std::count(thin.begin(),thin.end(),1)==8,
            "subcell cross section");
        for(int i=2;i<10;i++){
            int count=0;const int stride=k==0?1:k==1?12:144;
            for(int j=0;j<12*12*12;j++)if(j/stride%12==i)count+=thin[j];
            expect(count==1,"single feature in each occupied slice");
        }
    }
    H split({{14,10,12},{0.,0.,0.},1.,8});
    box(split,{2.,3.,3.},{5.,3.6,3.6});box(split,{7.,3.,3.},{10.,3.6,3.6});
    auto segment=split.measure(.25,0);
    for(int x=5;x<7;x++)expect(segment[(3*10+3)*14+x]==0,"filled exterior gap");
    H::Mask test(125,0);
    int i=62;
    for(int offset:{-1,1,-5,5,-25,25})test[i+offset]=1;
    auto open=test;open[i-1]=0;
    expect(H::seal(test,{5,5,5})==1&&test[i]&&H::seal(test,{5,5,5})==0,"cavity");
    expect(H::seal(open,{5,5,5})==0&&!open[i],"open passage");
    reject([&]{hull.measure(-1.);});reject([&]{hull.measure(.5,4);});
    reject([&]{hull.add({0.,NAN,0.},a,b);});reject([&]{H::seal(test,{4,5,5});});
    reject([&]{H bad({{1024,1024,1024},{},1.,8});});
    reject([&]{H bad({{1,1,1},{},0.,8});});
    std::cout<<"PASS compact depth hull, duplicate faces, 3 slender axes, air gap, sealed cavity, bad inputs\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
