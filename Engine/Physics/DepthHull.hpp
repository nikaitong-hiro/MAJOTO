#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <bit>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace ge::physics {
// Offline exterior approximation for triangle soups, including open and
// double-sided sheets. Build each independently moving assembly separately.
// Orthogonal ray spans cannot resolve overhangs hidden from all three axes.
class DepthHull {
public:
    using I=std::array<int,3>;
    using P=std::array<double,3>;
    using Mask=std::vector<std::uint8_t>;
    struct Grid {I cells; P origin;double spacing;int samples;};
private:
    struct Depth {
        double nearDepth=std::numeric_limits<double>::infinity();
        double farDepth=-std::numeric_limits<double>::infinity();
    };
    Grid g;
    std::array<std::vector<Depth>,3> maps;
    int count;
    void project(int axis,P a,P b,P c){
        const int u=(axis+1)%3,v=(axis+2)%3;
        const double x=b[u]-a[u],y=b[v]-a[v],f=c[u]-a[u],t=c[v]-a[v];
        const double det=x*t-y*f;
        if(std::abs(det)<1.e-13)return;
        const int n=g.samples,w=n*g.cells[u];
        const auto lower=[&](int k){return std::max(0,int(std::floor(n*std::min({a[k],b[k],c[k]}))));};
        const auto upper=[&](int k){return std::min(n*g.cells[k]-1,int(std::floor(n*std::max({a[k],b[k],c[k]}))));};
        const int i0=lower(u),i1=upper(u),j0=lower(v),j1=upper(v);
        for(int j=j0;j<=j1;j++)for(int i=i0;i<=i1;i++){
            const double r=(i+.5)/n-a[u],s=(j+.5)/n-a[v];
            const double p=(r*t-s*f)/det,q=(s*x-r*y)/det;
            if(p< -1.e-11||q< -1.e-11||p+q>1.+1.e-11)continue;
            const double d=a[axis]+p*(b[axis]-a[axis])+q*(c[axis]-a[axis]);
            auto& line=maps[axis][j*w+i];
            line.nearDepth=std::min(line.nearDepth,d);
            line.farDepth=std::max(line.farDepth,d);
        }
    }
public:
    explicit DepthHull(Grid grid):g(grid){
        for(int k=0;k<3;k++)
            if(g.cells[k]<1||g.cells[k]>2048||!std::isfinite(g.origin[k]))throw std::invalid_argument("depth grid axis");
        if(!(g.spacing>0.&&std::isfinite(g.spacing))||g.samples<1||g.samples>32||
           std::int64_t(g.cells[0])*g.cells[1]*g.cells[2]>4'194'304)throw std::invalid_argument("depth grid");
        count=g.cells[0]*g.cells[1]*g.cells[2];
        std::int64_t rays=0;
        for(int k:g.cells)rays+=std::int64_t(count/k)*g.samples*g.samples;
        if(rays>16'777'216)throw std::invalid_argument("depth sample budget");
        for(int k=0;k<3;k++)maps[k].resize(count/g.cells[k]*g.samples*g.samples);
    }
    void add(P a,P b,P c){
        auto local=[&](P p){
            for(int k=0;k<3;k++){
                p[k]=(p[k]-g.origin[k])/g.spacing;
                if(!(std::abs(p[k])<=1.e6))throw std::invalid_argument("bad depth vertex");
            }
            return p;
        };
        a=local(a);b=local(b);c=local(c);
        for(int k=0;k<3;k++)project(k,a,b,c);
    }
    Mask measure(double coverage=.25,int slenderAxis=-1)const{
        if(slenderAxis< -1||slenderAxis>2)throw std::invalid_argument("depth support axis");
        if(!(coverage>0.&&coverage<=1.))throw std::invalid_argument("depth coverage");
        const int n=g.samples;
        const I stride{1,g.cells[0],g.cells[0]*g.cells[1]};
        // Clamp the depth segment to each cell on the ray before averaging.
        // For each axis this is the average fraction of occupied depth.
        std::vector<std::array<float,3>> occupied(count);
        for(int k=0;k<3;k++){
            const int u=(k+1)%3,v=(k+2)%3,w=n*g.cells[u],h=n*g.cells[v];
            for(int j=0;j<h;j++)for(int i=0;i<w;i++){
                const auto& ray=maps[k][j*w+i];
                const double a=std::max(0.,ray.nearDepth),b=std::min(double(g.cells[k]),ray.farDepth);
                if(!(a<b))continue;
                const int offset=(j/n)*stride[v]+(i/n)*stride[u];
                for(int m=int(a);m<b;m++){
                    const double segment=std::min(b,m+1.)-std::max(a,double(m));
                    occupied[offset+m*stride[k]][k]+=float(segment);
                }
            }
        }
        Mask result(count);
        for(int index=0;index<count;index++){
            auto d=occupied[index];
            result[index]=std::min({d[0],d[1],d[2]})>=coverage*n*n;
        }
        // An opt-in sub-cell feature may straddle four cells. Preserve one
        // best-supported cell per occupied cross section when all samples
        // independently fall below threshold. Do not bridge empty sections.
        if(slenderAxis>=0){
            struct Slice {bool covered{};double total{},peak{};int candidate{};};
            std::vector<Slice> sections(g.cells[slenderAxis]);
            for(int i=0;i<count;i++){
                auto& a=sections[(i/stride[slenderAxis])%g.cells[slenderAxis]];
                auto d=occupied[i];
                const double strength=std::min({d[0],d[1],d[2]})/(n*n);
                a.total+=strength;
                if(result[i])a.covered=true;
                if(strength>a.peak){a.candidate=i;a.peak=strength;}
            }
            for(auto s:sections)if(!s.covered&&s.total>=coverage*.5)result[s.candidate]=1;
        }
        return result;
    }
    // The fluid domain touches a side or the roof. Six-connected cavities
    // without an exterior path must not retain independent pockets of gas.
    static int seal(Mask& body,I size){
        const auto [nx,ny,nz]=size;
        for(int n:size)if(n<1||n>2048)throw std::invalid_argument("seal axis");
        if(size_t(nx)*ny*nz!=body.size()||body.size()>4'194'304)throw std::invalid_argument("seal mask");
        if(nx>=16&&nx<=64&&body.size()>=16384)return sealRows(body,size);
        // A run along X is connected internally. Only its overlap with
        // neighbouring rows can grow the exterior. Queue each air run once,
        // with explicit coordinates so expansion needs no integer division.
        struct Run {std::uint16_t lo,hi,y,z;};
        std::vector<Run> queue;
        queue.reserve(std::min<size_t>(size_t(ny)*nz,65536));
        Mask seen=body; // nonzero input labels are walls
        auto visit=[&](int y,int z,int lo,int hi){
            auto row=seen.data()+(z*ny+y)*nx;
            while(lo<hi){
                int i=int(std::find(row+lo,row+hi,0)-row);
                if(i==hi)return;
                int a=i,b=i+1;
                while(a&&row[a-1]==0)--a;
                while(b<nx&&row[b]==0)++b;
                std::fill(row+a,row+b,std::uint8_t(1));
                queue.push_back({std::uint16_t(a),std::uint16_t(b),std::uint16_t(y),std::uint16_t(z)});
                lo=b;
            }
        };
        for(int z=0;z<nz;z++)for(int y=0;y<ny;y++){
            // The floor is impermeable. Inlet, roof and sides remain open.
            if(!z||z+1==nz||y+1==ny)visit(y,z,0,nx);
            else{visit(y,z,0,1);visit(y,z,nx-1,nx);}
        }
        while(!queue.empty()){
            const auto [a,b,y,z]=queue.back();queue.pop_back();
            if(y)visit(y-1,z,a,b);
            if(y+1<ny)visit(y+1,z,a,b);
            if(z)visit(y,z-1,a,b);
            if(z+1<nz)visit(y,z+1,a,b);
        }
        int filled=0;
        for(size_t i=0;i<body.size();i++)if(!seen[i]){body[i]=1;++filled;}
        return filled;
    }
private:
    // One bit per air cell. Rows are never joined diagonally and y=0
    // remains a wall unless reached from an open side. Labels are immutable.
    static int sealRows(Mask& body,I size){
        using Word=std::uint64_t;
        const auto [nx,ny,nz]=size;
        const Word sides=1|(Word(1)<<(nx-1));
        std::vector<Word> unseen(ny*nz);
        struct Frontier {int y,z;Word bits;};
        std::vector<Frontier> queue;
        queue.reserve(ny*nz);
        auto visit=[&](int y,int z,Word incoming){
            Word& row=unseen[z*ny+y];
            Word hits=row&incoming;
            if(!hits)return;
            Word reached=0;
            if(hits==row){reached=row;row=0;}
            else while(hits){
                // Flood the full run around the lowest hit. Adding the
                // leftmost bit flips that run, including a run ending at 63.
                const Word point=hits&(~hits+1);
                const Word start=Word(1)<<std::bit_width((point-1)&~row);
                const Word run=((row+start)^row)&row;
                reached|=run;row&=~run;hits&=~run;
            }
            queue.push_back({y,z,reached});
        };
        for(int z=0;z<nz;++z)for(int y=0;y<ny;++y){
            const auto base=body.data()+(z*ny+y)*nx;
            Word open=0;
            int i=0;
#if defined(_M_X64) || defined(__SSE2__)
            for(;i+16<=nx;i+=16){
                auto cells=_mm_loadu_si128(reinterpret_cast<const __m128i*>(base+i));
                open|=Word(_mm_movemask_epi8(_mm_cmpeq_epi8(cells,_mm_setzero_si128())))<<i;
            }
#endif
            for(;i<nx;++i)open|=Word(base[i]==0)<<i;
            unseen[z*ny+y]=open;
            visit(y,z,(!z||z+1==nz||y+1==ny)?open:sides);
        }
        while(!queue.empty()){
            const auto [y,z,bits]=queue.back();queue.pop_back();
            if(y)visit(y-1,z,bits);
            if(y+1<ny)visit(y+1,z,bits);
            if(z)visit(y,z-1,bits);
            if(z+1<nz)visit(y,z+1,bits);
        }
        int filled=0;
        for(size_t r=0;r<unseen.size();++r)for(Word bits=unseen[r];bits;bits&=bits-1){
            body[r*nx+std::countr_zero(bits)]=1;
            ++filled;
        }
        return filled;
    }
};
}
