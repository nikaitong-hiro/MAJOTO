#pragma once
#include "Physics/FlowPatch.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ge::physics {
// Stationary, low-speed experiment. Input and all returned positions are
// in the object's test frame. The floor is floorDistance metres below it.
class FlowStudy {
public:
    using V=math::Vec3;
    struct Domain {int x,y,z;double spacing,floorDistance;bool local{},clipFaces{};};
    struct Sample {V point;double speed,seconds;};
    // Tags on opposite sides of one continuous solid interval. Zero means
    // unselected (including obstructions) or no triangle at that sample.
    struct Projection {unsigned char nearTag{},farTag{};};
    using Footprint=std::array<Projection,16>;
private:
    FlowBox grid_;
    std::unique_ptr<FlowPatch> patch_;
    // 4 x 4 horizontal quadrature, X varies fastest.
    std::vector<Footprint> footprints_;
    void project(std::span<const V> points,std::span<const unsigned> triangles,
                 std::span<const unsigned char> selected){
        const auto& body=wallGrid();
        const int nx=body.count(0),nz=body.count(2);
        const double dx=body.spacing();
        auto base=body.point(0,0,0)-V{.5*dx,0,.5*dx};
        struct Hit {double y;unsigned char tag;};
        std::vector<std::vector<Hit>> columns(std::size_t(nx)*nz*16);
        // Project the posed mesh, including occluding non-wing geometry.
        for(std::size_t i=0;i<triangles.size();i+=3){
            auto a=points[triangles[i]]+offset_,b=points[triangles[i+1]]+offset_,c=points[triangles[i+2]]+offset_;
            V u=b-a,v=c-a;
            double det=u.x*v.z-v.x*u.z;
            if(std::abs(det)<1.e-14)continue;
            const int x0=int((std::min({a.x,b.x,c.x})-base.x)/dx);
            const int x1=int((std::max({a.x,b.x,c.x})-base.x)/dx);
            const int z0=int((std::min({a.z,b.z,c.z})-base.z)/dx);
            const int z1=int((std::max({a.z,b.z,c.z})-base.z)/dx);
            for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)
                for(int s=0;s<16;++s){
                    const double px=base.x+(x+((s%4)+.5)*.25)*dx-a.x;
                    const double pz=base.z+(z+((s/4)+.5)*.25)*dx-a.z;
                    const double r=(px*v.z-pz*v.x)/det,t=(pz*u.x-px*u.z)/det;
                    if(r< -1.e-9||t< -1.e-9||r+t>1.+1.e-9)continue;
                    columns[16*(z*nx+x)+s].push_back({a.y+r*u.y+t*v.y,selected[i/3]});
                }
        }
        footprints_.resize(body.wallCount());
        for(int i=0;i<body.wallCount();++i){
            const auto [p,n]=body.wall(i);
            if(n.y==0.)continue;
            // Stop at the next fluid gap. A wing above an extended wheel
            // must not receive the pressure on that wheel's bottom face.
            double depth=0.;
            for(auto q=p+n*(.5*dx);body.contains(q)&&body.blocked(q);q=q+n*dx)depth+=dx;
            const int x=int((p.x-base.x)/dx),z=int((p.z-base.z)/dx);
            for(int s=0;s<16;++s){
                double first=depth+1.,last=-1.;
                auto& sample=footprints_[i][s];
                for(auto hit:columns[16*(z*nx+x)+s]){
                    const double d=(hit.y-p.y)*n.y;
                    if(d< -1.e-8||d>depth+1.e-8)continue;
                    // At a coplanar seam prefer the occluder, then the
                    // lower tag, regardless of mesh submission order.
                    if(d<first||(d==first&&hit.tag<sample.nearTag)){
                        first=d;sample.nearTag=hit.tag;
                    }
                    if(d>last||(d==last&&hit.tag<sample.farTag)){
                        last=d;sample.farTag=hit.tag;
                    }
                }
            }
        }
    }
    V offset_;
    struct Weight {int owner;float weight;};
    std::vector<Weight> weights_;
    std::vector<std::size_t> ends_;
    std::vector<float> values_;
    // Intersect a triangle with each spanned X/Z column. Its vertical
    // projection inside that column is a connected interval, even for a
    // vertical fin. A grid-aligned plane belongs to the positive cell.
    struct Polygon {
        std::array<V,12> p{};
        int size=0;
        static double at(V v,int axis){return axis==0?v.x:axis==1?v.y:v.z;}
        Polygon clip(int axis,double plane,bool lower)const{
            Polygon out;
            if(!size)return out;
            V a=p[size-1];
            for(int i=0;i<size;++i){
                V b=p[i];
                double da=at(a,axis)-plane,db=at(b,axis)-plane;
                if((da<0&&db>0)||(da>0&&db<0))out.p[out.size++]=a+(b-a)*(da/(da-db));
                if(lower?db>=0:db<=0)out.p[out.size++]=b;
                a=b;
            }
            return out;
        }
        Polygon slab(int axis,int cell)const{
            return clip(axis,cell,true).clip(axis,cell+1.,false);
        }
        std::pair<int,int> extent(int axis)const{
            double lo=at(p[0],axis),hi=lo;
            for(int i=1;i<size;++i){
                double u=at(p[i],axis);lo=std::min(lo,u);hi=std::max(hi,u);
            }
            // Ignore edge-only contacts. A zero-width sheet still owns a cell.
            int low=int(std::floor(lo));
            return {low,std::max(low,int(std::ceil(hi))-1)};
        }
    };
    static void coverTriangle(std::vector<unsigned char>& mask,const FlowBox& box,V a,V b,V c){
        const auto normal=cross(b-a,c-a);
        if(dot(normal,normal)==0.)return;
        const double h=box.spacing();
        const V base=box.point(0,0,0)-V{.5*h,.5*h,.5*h};
        auto index=[&](V p){return (p-base)*(1./h);};
        const Polygon face{{index(a),index(b),index(c)},3};
        auto [x0,x1]=face.extent(0);
        for(int x=x0;x<=x1;++x){
            auto strip=face.slab(0,x);
            if(strip.size<3)continue;
            auto [z0,z1]=strip.extent(2);
            for(int z=z0;z<=z1;++z){
                auto column=strip.slab(2,z);
                if(column.size<3)continue;
                auto [y0,y1]=column.extent(1);
                for(int y=y0;y<=y1;++y)
                    mask.at(x+box.count(0)*(y+box.count(1)*z))=1;
            }
        }
    }
    void raster(std::span<const V> points,std::span<const unsigned> triangles,
                std::span<const unsigned char> tags,std::span<const V> normals,bool clipFaces){
        const auto& body=wallGrid();
        if((!tags.empty()&&tags.size()!=triangles.size()/3)||(!normals.empty()&&normals.size()!=points.size()))
            throw std::invalid_argument("surface attribute count");
        if(points.empty()||triangles.empty()||triangles.size()%3)throw std::invalid_argument("empty or partial surface");
        const int nx=body.count(0),ny=body.count(1),nz=body.count(2);
        const auto dx=body.spacing();
        const V middle=(body.point(0,0,0)+body.point(nx-1,ny-1,nz-1))*.5;
        for(auto v:points){
            const auto p=v+offset_;
            // Keep a fluid cell around the body, also needed for sampling.
            if(!(std::abs(p.x-middle.x)<(.5*nx-1)*dx && std::abs(p.z-middle.z)<(.5*nz-1)*dx &&
                p.y>dx && p.y<(ny-1)*dx))throw std::invalid_argument("surface outside test section");
        }
        std::vector<unsigned char> mask(std::size_t(nx)*ny*nz);
        for(std::size_t t=0;t<triangles.size();t+=3){
            for(auto index:triangles.subspan(t,3))
                if(index>=points.size())throw std::invalid_argument("invalid surface index");
            V a=points[triangles[t]],b=points[triangles[t+1]],c=points[triangles[t+2]];
            if(clipFaces){
                coverTriangle(mask,body,a+offset_,b+offset_,c+offset_);
                continue;
            }
            V u=b-a,v=c-a;
            const int n=std::max(1,int(std::ceil(std::max({length(u),length(v),length(c-b)})/(dx*.35))));
            for(int j=0;j<=n;++j)for(int i=0;i<=n-j;++i){
                auto k=body.number(a+u*(double(i)/n)+v*(double(j)/n)+offset_);
                mask[k]=1;
            }
        }
        // Six-connected exterior flood fill. Do not seal open passages.
        std::vector<int> q{0};mask[0]=2;
        auto visit=[&](int i){if(!mask[i]){mask[i]=2;q.push_back(i);}};
        for(std::size_t i=0;i<q.size();++i){
            int k=q[i],x=k%nx,y=k/nx%ny,z=k/(nx*ny);
            if(x>0)visit(k-1);
            if(x+1<nx)visit(k+1);
            if(y>0)visit(k-nx);
            if(y+1<ny)visit(k+nx);
            if(z>0)visit(k-nx*ny);
            if(z+1<nz)visit(k+nx*ny);
        }
        for(auto& m:mask)m=m!=2;
        if(patch_)patch_->seed(grid_,mask);
        else grid_.mask(mask);
        if(!tags.empty())project(points,triangles,tags);
        // Keep opposing pressure samples separate even for a one-cell foil.
        // Faces point from fluid into solid, opposite to outward mesh normals.
        std::vector<int> first(mask.size(),-1),next(body.wallCount());
        values_.resize(body.wallCount());
        for(int i=0;i<body.wallCount();++i){
            auto k=body.wallOwner(i);
            next[i]=first[k];first[k]=i;
        }
        for(std::size_t vertex=0;vertex<points.size();++vertex){
            V p=points[vertex]+offset_;
            auto base=body.number(p);
            const auto start=weights_.size();
            double norm=0.;
            V n=normals.empty()?V{}:normals[vertex];
            bool oriented=dot(n,n)>1.e-10;
            for(int z=-1;z<=1;++z)for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
                int k=base+(z*ny+y)*nx+x;
                for(int i=first[k];i>=0;i=next[i]){
                    const auto face=body.wall(i);
                    const auto d=face.centre-p;
                    const double alignment=oriented?-dot(n,face.normal):1.;
                    if(alignment<=0.)continue;
                    double w=alignment/(.16*dx*dx+dot(d,d));
                    weights_.push_back({i,float(w)});norm+=w;
                }
            }
            for(auto i=start;i<weights_.size();++i)weights_[i].weight/=float(norm);
            ends_.push_back(weights_.size());
        }
    }
public:
    FlowStudy(Domain d,std::span<const V> points,std::span<const unsigned> indices,V inlet,
              FlowBox::Execution path=FlowBox::Execution::automatic,
              std::span<const unsigned char> tags={},std::span<const V> normals={})
        :grid_(d.x,d.y,d.z,d.spacing,path),offset_{0,d.floorDistance,0}{
        if(d.local){
            // The coupled solver requires all solid faces inside the child.
            // Rasterise the original triangles there, never subdivide the mask.
            std::vector<unsigned char> bounds(std::size_t(d.x)*d.y*d.z);
            for(auto point:points){
                V p=point+offset_;
                if(!grid_.contains(p))throw std::invalid_argument("surface outside test section");
                bounds[grid_.number(p)]=1;
            }
            patch_=std::make_unique<FlowPatch>(grid_,FlowPatch::enclose(grid_,bounds,3));
            grid_.reset(inlet);
        }
        raster(points,indices,tags,normals,d.clipFaces);
        if(patch_)patch_->condition(grid_,{},200);
        else {grid_.reset(inlet);grid_.condition(200);}
    }
    const FlowBox& grid() const{return grid_;}
    const FlowBox& wallGrid() const{return patch_?patch_->child():grid_;}
    const FlowBox& field(V p) const{return patch_&&patch_->child().contains(p)?patch_->child():grid_;}
    int activeCells() const{return patch_?patch_->audit.active:grid_.count(0)*grid_.count(1)*grid_.count(2);}
    double seamError() const{return patch_?patch_->fluxError(grid_):0.;}
    // Non-zero triangle tags form the selected surface. Each entry counts
    // samples in a quarter-width X strip. Sum the four entries and divide by 16.
    const Footprint& footprint(int i)const{return footprints_.at(i);}
    std::array<unsigned char,4> coverage(int i)const{
        std::array<unsigned char,4> count{};
        const auto& area=footprint(i);
        for(int s=0;s<16;++s)if(area[s].nearTag)++count[s%4];
        return count;
    }
    FlowBox::Report step(V inlet,double density,double dt,int iterations=28,std::span<V> facePressure={}){
        FlowBox::Skin skin{};skin.facePressure=facePressure;
        if(patch_)return patch_->advance(grid_,inlet,density,dt,offset_,iterations,skin);
        return grid_.advance(inlet,density,dt,offset_,iterations,skin);
    }
    void surface(std::span<float> pa){
        if(pa.size()!=ends_.size())throw std::invalid_argument("wrong pressure buffer size");
        const auto& body=wallGrid();
        for(int i=0;i<body.wallCount();++i){
            auto f=body.wall(i);
            values_[i]=float(body.pressure(f.centre-f.normal*(.5*body.spacing())));
        }
        std::size_t j=0;
        for(std::size_t i=0;i<pa.size();++i){
            float value=0;
            for(;j<ends_[i];++j)value+=weights_[j].weight*values_[weights_[j].owner];
            pa[i]=value;
        }
    }
    // Instantaneous streamline in the current field, midpoint integration
    // with local transit time. Refuse diagonal cuts through thin solid cells.
    void trace(V start,std::vector<Sample>& line,int limit=520) const{
        line.clear();
        V p=start+offset_;
        double t=0;
        auto open=[&](V a){return grid_.contains(a)&&!field(a).blocked(a);};
        for(int n=0;n<limit&&open(p);++n){
            const double ds=.6*field(p).spacing();
            auto v=field(p).velocity(p);
            double u=length(v);
            if(!(u>.12))break;
            line.push_back({p-offset_,u,t});
            auto mid=p+v*(.5*ds/u);
            if(!open(mid))break;
            auto m=field(mid).velocity(mid);
            double speed=length(m);
            if(!(speed>.12))break;
            auto next=p+m*(ds/speed);
            if(!open(next))break;
            // At most one crossing per axis. Test all possible intermediate
            // voxels before accepting an edge or corner crossing.
            if(!open({p.x,p.y,next.z})||!open({p.x,next.y,p.z})||!open({next.x,p.y,p.z})||
               !open({next.x,next.y,p.z})||!open({next.x,p.y,next.z})||!open({p.x,next.y,next.z}))break;
            p=next;t+=ds/speed;
        }
    }
};
}
